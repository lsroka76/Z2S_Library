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
// the values of one running script
struct Bank {
  uint8_t*      data;                     // MAX_BYTES, kept once allocated
  size_t        len;
  uint8_t       keys;
  uint8_t       slot;                     // whose values these are, or NO_SLOT
  volatile bool dirty;
  volatile bool soon;
  bool          written;                  // write_ms is valid
  uint32_t      first_ms, last_ms, write_ms;
};
constexpr uint8_t BANKS = Z2S_LuaLib::SLOTS;
Bank*             s_banks = nullptr;      // BANKS of them, in PSRAM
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

Rec recAt(const Bank& b, size_t pos) {
  Rec r;
  memcpy(&r, b.data + pos, sizeof(r));
  return r;
}
size_t recSize(const Rec& r) { return sizeof(Rec) + r.key_len + r.len; }

// position of the key's record, b.len = there is none
size_t find(const Bank& b, const char* key, size_t key_len) {
  size_t pos = 0;
  while (pos < b.len) {
    const Rec r = recAt(b, pos);
    if (r.key_len == key_len && memcmp(b.data + pos + sizeof(Rec), key, key_len) == 0) break;
    pos += recSize(r);
  }
  return pos;
}

void markChanged(Bank& b) {
  const uint32_t now = millis();
  if (!b.dirty) b.first_ms = now;
  b.last_ms = now;
  b.dirty   = true;
}

void empty(Bank& b) {
  b.len   = 0;
  b.keys  = 0;
  b.dirty = false;
  b.soon  = false;
}

// checks what came from the file and counts the keys
bool validData(Bank& b) {
  b.keys = 0;
  size_t pos = 0;
  while (pos < b.len) {
    if (b.len - pos < sizeof(Rec)) return false;
    const Rec r = recAt(b, pos);
    if (r.key_len == 0 || r.key_len > KEY_MAX || recSize(r) > b.len - pos) return false;
    bool ok = false;
    switch (static_cast<Type>(r.type)) {
      case Type::BOOL:  ok = r.len == 1; break;
      case Type::INT:
      case Type::FLOAT: ok = r.len == 4; break;
      case Type::TEXT:
      case Type::JSON:  ok = true; break;
      default: break;
    }
    if (!ok || ++b.keys > MAX_KEYS) return false;
    pos += recSize(r);
  }
  return true;
}

size_t blocks(size_t len) {
  return len ? (len + sizeof(FileHeader) + 16 + FS_BLOCK - 1) / FS_BLOCK : 0;
}

Bank* bankAt(uint8_t i) { return s_banks && i < BANKS ? &s_banks[i] : nullptr; }

// the open bank of a script, nullptr = it doesn't run
Bank* bankOf(uint8_t slot) {
  for (uint8_t i = 0; s_banks && i < BANKS; ++i)
    if (s_banks[i].slot == slot) return &s_banks[i];
  return nullptr;
}

bool flushLocked(Bank& b) {
  if (b.slot == NO_SLOT || !b.dirty) return true;
  b.soon     = false;
  b.written  = true;                      // a failed write is not repeated at once either
  b.write_ms = millis();
  const Name file(b.slot);
  bool ok;
  if (b.len == 0) {
    ok = drop(file.s);
  } else if (blocks(b.len) > blocks(s_sizes[b.slot]) &&
             Z2S_LuaLib::fsFree() < FS_KEEP_FREE) {   // slow, so only when the file grows
    say("z2s.storage: not saved, the gateway's file system is almost full");
    return false;
  } else {
    FileHeader h = {};
    h.magic   = MAGIC;
    h.version = 1;
    const Z2S_FsPart parts[] = {{&h, sizeof(h)}, {b.data, b.len}};
    ok = Z2S_saveFilePartsWithCRC(file.s, parts, 2);
  }
  if (!ok) {
    say("z2s.storage: not saved, the file system refused");
    return false;
  }
  b.dirty         = false;
  s_sizes[b.slot] = static_cast<uint16_t>(b.len);
  log_i("[LUA] stored values saved (%u keys, %u B, %lu ms)", static_cast<unsigned>(b.keys),
        static_cast<unsigned>(b.len), static_cast<unsigned long>(millis() - b.write_ms));
  return true;
}

}  // namespace

/*****************************************************************************/

void begin(uint32_t used_slots, bool running, uint8_t running_slot) {
  if (!s_mtx) s_mtx = xSemaphoreCreateMutexStatic(&s_mtx_buf);
  if (!s_banks) {
    s_banks = static_cast<Bank*>(heap_caps_calloc(BANKS, sizeof(Bank), Z2S_LUA_MALLOC_CAPS));
    for (uint8_t i = 0; s_banks && i < BANKS; ++i) s_banks[i].slot = NO_SLOT;
  }
  if (!s_banks) log_e("[LUA] no memory for z2s.storage");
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

bool open(uint8_t slot, uint8_t bank) {
  Lock lock;
  Bank* bp = bankAt(bank);
  if (!lock || !bp || slot >= PLACES) return false;
  Bank& b = *bp;
  flushLocked(b);                                     // nothing to do after close()
  empty(b);
  b.slot = NO_SLOT;
  if (!b.data) b.data = static_cast<uint8_t*>(heap_caps_malloc(MAX_BYTES, Z2S_LUA_MALLOC_CAPS));
  if (!b.data) return false;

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
        b.len = size - sizeof(h);
        memcpy(b.data, buf + sizeof(h), b.len);
        damaged = h.magic != MAGIC || h.version != 1 || !validData(b);
      }
      heap_caps_free(buf);
    }
  }
  if (st == Z2S_FsLoadResult::CORRUPT) damaged = true;
  else if (st != Z2S_FsLoadResult::OK && st != Z2S_FsLoadResult::NOT_FOUND) return false;

  if (damaged) {
    say("z2s.storage: the stored values are damaged, starting without them");
    empty(b);
  }
  b.slot        = slot;
  s_sizes[slot] = static_cast<uint16_t>(b.len);
  return true;
}

void close(uint8_t bank) {
  Lock lock;
  Bank* b = bankAt(bank);
  if (!lock || !b) return;
  flushLocked(*b);
  empty(*b);
  b->slot = NO_SLOT;
}

void close() {
  for (uint8_t i = 0; i < BANKS; ++i) close(i);
}

Type get(const char* key, size_t key_len, void* dst, size_t& len, uint8_t bank) {
  len = 0;
  Lock lock;
  const Bank* bp = bankAt(bank);
  if (!lock || !bp || bp->slot == NO_SLOT) return Type::NONE;
  const Bank& b = *bp;
  const size_t pos = find(b, key, key_len);
  if (pos >= b.len) return Type::NONE;
  const Rec r = recAt(b, pos);
  len = r.len;
  memcpy(dst, b.data + pos + sizeof(Rec) + key_len, len);
  return static_cast<Type>(r.type);
}

const char* set(const char* key, size_t key_len, Type type, const void* data, size_t len,
                uint8_t bank) {
  Lock lock;
  if (!lock) return "busy";
  Bank* bp = bankAt(bank);
  if (!bp || bp->slot == NO_SLOT) return "the stored values are not available";
  Bank& b = *bp;

  const size_t pos    = find(b, key, key_len);
  const bool   exists = pos < b.len;
  const size_t old    = exists ? recSize(recAt(b, pos)) : 0;

  if (type == Type::NONE) {
    if (!exists) return nullptr;
  } else {
    if (exists) {
      const Rec r = recAt(b, pos);
      if (r.type == static_cast<uint8_t>(type) && r.len == len &&
          memcmp(b.data + pos + sizeof(Rec) + key_len, data, len) == 0) {
        return nullptr;                               // nothing changed
      }
    } else if (b.keys >= MAX_KEYS) {
      return "too many keys";
    }
    if (len > MAX_BYTES || b.len - old + sizeof(Rec) + key_len + len > MAX_BYTES) return "full";
  }

  if (exists) {
    memmove(b.data + pos, b.data + pos + old, b.len - pos - old);
    b.len -= old;
    b.keys--;
  }
  if (type != Type::NONE) {
    const Rec r = {static_cast<uint8_t>(key_len), static_cast<uint8_t>(type),
                   static_cast<uint16_t>(len)};
    memcpy(b.data + b.len, &r, sizeof(r));
    memcpy(b.data + b.len + sizeof(r), key, key_len);
    memcpy(b.data + b.len + sizeof(r) + key_len, data, len);
    b.len += recSize(r);
    b.keys++;
  }
  markChanged(b);
  return nullptr;
}

void saveSoon(uint8_t bank) {
  Bank* b = bankAt(bank);
  if (b && b->dirty) b->soon = true;
}

void tick(uint32_t now) {
  for (uint8_t i = 0; s_banks && i < BANKS; ++i) {
    Bank& b = s_banks[i];
    if (!b.dirty) continue;
    // signed: a change from another task may be a moment newer than now
    auto since = [now](uint32_t t) { return static_cast<int32_t>(now - t); };
    if (b.written && since(b.write_ms) < static_cast<int32_t>(b.soon ? SOON_GAP_MS : MIN_GAP_MS)) continue;
    if (!b.soon && since(b.last_ms) < static_cast<int32_t>(QUIET_MS) &&
        since(b.first_ms) < static_cast<int32_t>(LATEST_MS)) continue;
    Lock lock;
    if (lock) flushLocked(b);
  }
}

bool flush() {
  Lock lock;
  bool ok = static_cast<bool>(lock);
  for (uint8_t i = 0; ok && s_banks && i < BANKS; ++i) ok = flushLocked(s_banks[i]) && ok;
  return ok;
}

/*****************************************************************************/

size_t used(uint8_t slot) {
  if (slot >= PLACES) return 0;
  const Bank* b = bankOf(slot);
  return b ? b->len : s_sizes[slot];                  // only shown, no lock needed
}

bool clear(uint8_t slot) {
  Lock lock;
  if (!lock || slot >= PLACES) return false;
  if (!drop(Name(slot).s)) return false;
  s_sizes[slot] = 0;
  if (Bank* b = bankOf(slot)) empty(*b);
  return true;
}

void forget(uint8_t slot) {
  Lock lock;
  if (!lock || slot >= PLACES) return;
  if (Bank* b = bankOf(slot)) {
    empty(*b);
    b->slot = NO_SLOT;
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
  if (Bank* b = bankOf(from)) b->slot = to;
}

}  // namespace Z2S_LuaStorage

#endif
