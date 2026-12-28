#include "z2s_lua_storage.h"

#if Z2S_ENABLE_LUA && !Z2S_LUA_LEAN

#include <Arduino.h>
#include <cstdio>
#include <cstring>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <z2s_little_fs.h>
#include "z2s_lua_library.h"

extern "C" void z2s_lua_write(const char* s, size_t l);   // the Lua console

namespace Z2S_LuaStorage {

namespace {

constexpr uint32_t MAGIC        = 0x54534C5AUL;   // "ZLST"
constexpr uint32_t LOCK_MS      = 3000;
constexpr uint32_t QUIET_MS     = 10000;  // write when nothing changed for this long,
constexpr uint32_t LATEST_MS    = 60000;  // but not later than this after a change
constexpr uint32_t MIN_GAP_MS   = 60000;  // between two writes
constexpr uint32_t SOON_GAP_MS  = 10000;  // the same after z2s.storage.save()
constexpr size_t   FS_KEEP_FREE = 64 * 1024;      // for the gateway's own files
constexpr size_t   FS_BLOCK     = 4096;
constexpr uint8_t  NO_SLOT      = 0xFF;
constexpr uint8_t  PLACES       = Z2S_LuaLib::SLOTS + 1;   // 0 = not in the library

struct FileHeader {
  uint32_t magic;
  uint8_t  version;
  uint8_t  reserved[3];
};
static_assert(sizeof(FileHeader) == 8, "FileHeader is stored in flash");

// Records one after another: this header, the key, the value. In flash too.
struct Rec {
  uint8_t  key_len;
  uint8_t  type;
  uint16_t len;
};
static_assert(sizeof(Rec) == 4, "Rec is stored in flash");

StaticSemaphore_t s_mtx_buf;
SemaphoreHandle_t s_mtx  = nullptr;
uint8_t*          s_data = nullptr;       // MAX_BYTES in PSRAM
size_t            s_len  = 0;
uint8_t           s_keys = 0;
uint8_t           s_slot = NO_SLOT;       // whose values s_data holds
volatile bool     s_dirty = false;
volatile bool     s_soon  = false;
bool              s_written = false;      // s_write_ms is valid
uint32_t          s_first_ms = 0, s_last_ms = 0, s_write_ms = 0;
uint16_t          s_sizes[PLACES] = {};   // of the files, without FileHeader

class Lock {
 public:
  Lock() : _ok(s_mtx && xSemaphoreTake(s_mtx, pdMS_TO_TICKS(LOCK_MS)) == pdTRUE) {}
  ~Lock() { if (_ok) xSemaphoreGive(s_mtx); }
  explicit operator bool() const { return _ok; }
  Lock(const Lock&)            = delete;
  Lock& operator=(const Lock&) = delete;
 private:
  bool _ok;
};

struct Name {
  char s[28];
  explicit Name(uint8_t slot, const char* ext = "") {
    snprintf(s, sizeof(s), "lua_st_%02u.z2s%s", static_cast<unsigned>(slot), ext);
  }
};

void say(const char* msg) {
  log_w("[LUA] %s", msg);
  z2s_lua_write(msg, strlen(msg));
  z2s_lua_write("\n", 1);
}

// deletes a file that may be missing; false = it is still there
bool drop(const char* name) {
  const int8_t there = Z2S_fileExists(name);
  return there == 0 || (there > 0 && Z2S_deleteFile(name));
}

Rec recAt(size_t pos) {
  Rec r;
  memcpy(&r, s_data + pos, sizeof(r));
  return r;
}
size_t recSize(const Rec& r) { return sizeof(Rec) + r.key_len + r.len; }

// position of the key's record, s_len = there is none
size_t find(const char* key, size_t key_len) {
  size_t pos = 0;
  while (pos < s_len) {
    const Rec r = recAt(pos);
    if (r.key_len == key_len && memcmp(s_data + pos + sizeof(Rec), key, key_len) == 0) break;
    pos += recSize(r);
  }
  return pos;
}

void markChanged() {
  const uint32_t now = millis();
  if (!s_dirty) s_first_ms = now;
  s_last_ms = now;
  s_dirty   = true;
}

void empty() {
  s_len   = 0;
  s_keys  = 0;
  s_dirty = false;
  s_soon  = false;
}

// checks what came from the file and counts the keys
bool validData() {
  s_keys = 0;
  size_t pos = 0;
  while (pos < s_len) {
    if (s_len - pos < sizeof(Rec)) return false;
    const Rec r = recAt(pos);
    if (r.key_len == 0 || r.key_len > KEY_MAX || recSize(r) > s_len - pos) return false;
    bool ok = false;
    switch (static_cast<Type>(r.type)) {
      case Type::BOOL:  ok = r.len == 1; break;
      case Type::INT:
      case Type::FLOAT: ok = r.len == 4; break;
      case Type::TEXT:
      case Type::JSON:  ok = true; break;
      default: break;
    }
    if (!ok || ++s_keys > MAX_KEYS) return false;
    pos += recSize(r);
  }
  return true;
}

size_t blocks(size_t len) {
  return len ? (len + sizeof(FileHeader) + 16 + FS_BLOCK - 1) / FS_BLOCK : 0;
}

bool flushLocked() {
  if (s_slot == NO_SLOT || !s_dirty) return true;
  s_soon     = false;
  s_written  = true;                      // a failed write is not repeated at once either
  s_write_ms = millis();
  const Name file(s_slot);
  bool ok;
  if (s_len == 0) {
    ok = drop(file.s);
  } else if (blocks(s_len) > blocks(s_sizes[s_slot]) &&
             Z2S_LuaLib::fsFree() < FS_KEEP_FREE) {   // slow, so only when the file grows
    say("z2s.storage: not saved, the gateway's file system is almost full");
    return false;
  } else {
    FileHeader h = {};
    h.magic   = MAGIC;
    h.version = 1;
    const Z2S_FsPart parts[] = {{&h, sizeof(h)}, {s_data, s_len}};
    ok = Z2S_saveFilePartsWithCRC(file.s, parts, 2);
  }
  if (!ok) {
    say("z2s.storage: not saved, the file system refused");
    return false;
  }
  s_dirty         = false;
  s_sizes[s_slot] = static_cast<uint16_t>(s_len);
  log_i("[LUA] stored values saved (%u keys, %u B, %lu ms)", static_cast<unsigned>(s_keys),
        static_cast<unsigned>(s_len), static_cast<unsigned long>(millis() - s_write_ms));
  return true;
}

}  // namespace

/*****************************************************************************/

void begin(uint32_t used_slots, bool running, uint8_t running_slot) {
  if (!s_mtx) s_mtx = xSemaphoreCreateMutexStatic(&s_mtx_buf);
  if (!s_data) s_data = static_cast<uint8_t*>(heap_caps_malloc(MAX_BYTES, Z2S_LUA_MALLOC_CAPS));
  if (!s_data) log_e("[LUA] no memory for z2s.storage");
  Lock lock;
  if (!lock) return;

  // The running script got its place in the library, but the file did not move
  if (running && running_slot && Z2S_fileExists(Name(running_slot).s) == 0 &&
      Z2S_fileExists(Name(0).s) > 0) {
    Z2S_renameFile(Name(0).s, Name(running_slot).s);
  }
  if (running && running_slot == 0) used_slots |= 1;
  else                              used_slots &= ~1UL;

  for (uint8_t i = 0; i < PLACES; ++i) {
    s_sizes[i] = 0;
    drop(Name(i, ".tmp").s);                          // left by a power cut
    if (!((used_slots >> i) & 1)) {
      drop(Name(i).s);
      continue;
    }
    const size_t size = Z2S_getFileSizeWithCRC(Name(i).s);
    if (size > sizeof(FileHeader) && size <= sizeof(FileHeader) + MAX_BYTES)
      s_sizes[i] = static_cast<uint16_t>(size - sizeof(FileHeader));
  }
}

bool open(uint8_t slot) {
  Lock lock;
  if (!lock || !s_data || slot >= PLACES) return false;
  flushLocked();                                      // nothing to do after close()
  empty();
  s_slot = NO_SLOT;

  const Name file(slot);
  Z2S_FsLoadResult st = Z2S_FsLoadResult::IO_ERROR;
  const size_t size = Z2S_getFileSizeWithCRC(file.s, &st);
  bool damaged = false;
  if (st == Z2S_FsLoadResult::OK) {
    if (size < sizeof(FileHeader) || size > sizeof(FileHeader) + MAX_BYTES) {
      damaged = true;
    } else {
      uint8_t* buf = static_cast<uint8_t*>(heap_caps_malloc(size, Z2S_LUA_MALLOC_CAPS));
      if (!buf) return false;
      st = Z2S_loadFileWithCRCEx(file.s, buf, size);
      if (st == Z2S_FsLoadResult::OK) {
        FileHeader h;
        memcpy(&h, buf, sizeof(h));
        s_len = size - sizeof(h);
        memcpy(s_data, buf + sizeof(h), s_len);
        damaged = h.magic != MAGIC || h.version != 1 || !validData();
      }
      heap_caps_free(buf);
    }
  }
  if (st == Z2S_FsLoadResult::CORRUPT) damaged = true;
  else if (st != Z2S_FsLoadResult::OK && st != Z2S_FsLoadResult::NOT_FOUND) return false;

  if (damaged) {
    say("z2s.storage: the stored values are damaged, starting without them");
    empty();
  }
  s_slot        = slot;
  s_sizes[slot] = static_cast<uint16_t>(s_len);
  return true;
}

void close() {
  Lock lock;
  if (!lock) return;
  flushLocked();
  empty();
  s_slot = NO_SLOT;
}

Type get(const char* key, size_t key_len, void* dst, size_t& len) {
  len = 0;
  Lock lock;
  if (!lock || s_slot == NO_SLOT) return Type::NONE;
  const size_t pos = find(key, key_len);
  if (pos >= s_len) return Type::NONE;
  const Rec r = recAt(pos);
  len = r.len;
  memcpy(dst, s_data + pos + sizeof(Rec) + key_len, len);
  return static_cast<Type>(r.type);
}

const char* set(const char* key, size_t key_len, Type type, const void* data, size_t len) {
  Lock lock;
  if (!lock) return "busy";
  if (s_slot == NO_SLOT) return "the stored values are not available";

  const size_t pos    = find(key, key_len);
  const bool   exists = pos < s_len;
  const size_t old    = exists ? recSize(recAt(pos)) : 0;

  if (type == Type::NONE) {
    if (!exists) return nullptr;
  } else {
    if (exists) {
      const Rec r = recAt(pos);
      if (r.type == static_cast<uint8_t>(type) && r.len == len &&
          memcmp(s_data + pos + sizeof(Rec) + key_len, data, len) == 0) {
        return nullptr;                               // nothing changed
      }
    } else if (s_keys >= MAX_KEYS) {
      return "too many keys";
    }
    if (len > MAX_BYTES || s_len - old + sizeof(Rec) + key_len + len > MAX_BYTES) return "full";
  }

  if (exists) {
    memmove(s_data + pos, s_data + pos + old, s_len - pos - old);
    s_len -= old;
    s_keys--;
  }
  if (type != Type::NONE) {
    const Rec r = {static_cast<uint8_t>(key_len), static_cast<uint8_t>(type),
                   static_cast<uint16_t>(len)};
    memcpy(s_data + s_len, &r, sizeof(r));
    memcpy(s_data + s_len + sizeof(r), key, key_len);
    memcpy(s_data + s_len + sizeof(r) + key_len, data, len);
    s_len += recSize(r);
    s_keys++;
  }
  markChanged();
  return nullptr;
}

void saveSoon() {
  if (s_dirty) s_soon = true;
}

void tick(uint32_t now) {
  if (!s_dirty) return;
  // signed: a change from another task may be a moment newer than now
  auto since = [now](uint32_t t) { return static_cast<int32_t>(now - t); };
  if (s_written && since(s_write_ms) < static_cast<int32_t>(s_soon ? SOON_GAP_MS : MIN_GAP_MS)) return;
  if (!s_soon && since(s_last_ms) < static_cast<int32_t>(QUIET_MS) &&
      since(s_first_ms) < static_cast<int32_t>(LATEST_MS)) return;
  flush();
}

bool flush() {
  Lock lock;
  return lock && flushLocked();
}

/*****************************************************************************/

size_t used(uint8_t slot) {
  if (slot >= PLACES) return 0;
  return slot == s_slot ? s_len : s_sizes[slot];      // only shown, no lock needed
}

bool clear(uint8_t slot) {
  Lock lock;
  if (!lock || slot >= PLACES) return false;
  if (!drop(Name(slot).s)) return false;
  s_sizes[slot] = 0;
  if (slot == s_slot) empty();
  return true;
}

void forget(uint8_t slot) {
  Lock lock;
  if (!lock || slot >= PLACES) return;
  if (slot == s_slot) {
    empty();
    s_slot = NO_SLOT;
  }
  drop(Name(slot).s);                                 // else begin() deletes it
  s_sizes[slot] = 0;
}

void move(uint8_t from, uint8_t to) {
  Lock lock;
  if (!lock || from >= PLACES || to >= PLACES || from == to) return;
  if (Z2S_fileExists(Name(from).s) != 0 && !Z2S_renameFile(Name(from).s, Name(to).s))
    log_w("[LUA] could not rename the stored values");  // begin() tries again
  s_sizes[to]   = s_sizes[from];
  s_sizes[from] = 0;
  if (from == s_slot) s_slot = to;
}

}  // namespace Z2S_LuaStorage

#endif
