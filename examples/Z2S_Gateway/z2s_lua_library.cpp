#include "z2s_lua_library.h"

#if Z2S_ENABLE_LUA

#include <Arduino.h>
#include <LittleFS.h>
#include <cstdio>
#include <cstring>
#include <string_view>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <z2s_little_fs.h>
#include "z2s_lua_fields.h"
#include "z2s_lua_settings.h"
#include "z2s_lua_storage.h"

namespace Z2S_LuaLib {

/*****************************************************************************/
// Files and state
/*****************************************************************************/

namespace {

constexpr const char* ACTIVE_FILE   = "lua_active.z2s";
constexpr const char* MERGED_FILE   = "lua_merged.z2s";
constexpr uint32_t    MERGED_MAGIC  = 0x474D4C5AUL;   // "ZLMG"
constexpr uint32_t    LIB_MAGIC     = 0x424C4C5AUL;   // "ZLLB"
constexpr uint32_t    ACTIVE_MAGIC  = 0x41434C5AUL;   // "ZLCA"
constexpr size_t      FS_HEADER     = 16;             // of a Z2S CRC file
constexpr size_t      FS_BLOCK      = 4096;
constexpr size_t      RUN_MARGIN    = 16 * 1024;      // left when a script is started
constexpr uint32_t    LOCK_MS       = 3000;

struct LibHeader {
  uint32_t magic;
  uint32_t text_len;
  uint32_t text_fnv;
  uint8_t  version;
  uint8_t  flags;                      // HAS_SETTINGS, HAS_TFT; 0 when older firmware saved it
  uint8_t  reserved[2];
  char     name[NAME_CAP];
};
constexpr uint8_t HAS_SETTINGS = 0x01, HAS_TFT = 0x02;
static_assert(sizeof(LibHeader) == 48, "LibHeader is stored in flash");

struct ActiveRecord {
  uint32_t magic;
  uint32_t text_len;
  uint32_t text_fnv;
  uint8_t  slot;
  uint8_t  reserved[3];
};
static_assert(sizeof(ActiveRecord) == 16, "ActiveRecord is stored in flash");

// The running script comes first. While another one takes its place, 'from' is
// the script before: whichever of the two a power cut leaves, the list is valid.
struct MergedRecord {
  uint32_t magic;
  uint8_t  from;                       // NO_SLOT = none
  uint8_t  count;
  uint8_t  slots[18];
};
static_assert(sizeof(MergedRecord) == 24 && SLOTS <= 18, "MergedRecord is stored in flash");
constexpr uint8_t NO_SLOT = 0xFF;

struct State {
  size_t  max_script;
  Running run;
  uint8_t merged_n;                    // without the running script
  uint8_t merged[SLOTS];
  Entry   slots[SLOTS];
};

StaticSemaphore_t s_mtx_buf;
SemaphoreHandle_t s_mtx = nullptr;
State*            s     = nullptr;   // allocated by begin(): nothing while Lua is off
bool              s_ready = false;

class Lock {
 public:
  explicit Lock(uint32_t wait_ms = LOCK_MS)
      : _ok(s_mtx && s_ready && xSemaphoreTake(s_mtx, pdMS_TO_TICKS(wait_ms)) == pdTRUE) {}
  ~Lock() { if (_ok) xSemaphoreGive(s_mtx); }
  explicit operator bool() const { return _ok; }
  Lock(const Lock&)            = delete;
  Lock& operator=(const Lock&) = delete;
 private:
  bool _ok;
};

uint32_t fnv1a(const void* data, size_t len, uint32_t h = 0x811C9DC5UL) {
  const uint8_t* p = static_cast<const uint8_t*>(data);
  for (size_t i = 0; i < len; ++i) {
    h ^= p[i];
    h *= 0x01000193UL;
  }
  return h;
}

struct SlotFile {
  char name[24];
  explicit SlotFile(uint8_t slot) {
    snprintf(name, sizeof(name), "lua_lib_%02u.z2s", static_cast<unsigned>(slot));
  }
};

Entry& at(uint8_t slot) { return s->slots[slot - 1]; }
bool   valid(uint8_t slot) { return slot >= 1 && slot <= SLOTS; }

size_t blocks(size_t bytes) {
  return (bytes + FS_HEADER + FS_BLOCK - 1) / FS_BLOCK * FS_BLOCK;
}

Res fromFs(Z2S_FsLoadResult r) {
  switch (r) {
    case Z2S_FsLoadResult::OK:            return Res::OK;
    case Z2S_FsLoadResult::NOT_FOUND:     return Res::NOT_FOUND;
    case Z2S_FsLoadResult::CORRUPT:       return Res::DAMAGED;
    case Z2S_FsLoadResult::MUTEX_TIMEOUT: return Res::BUSY;
    default:                              return Res::IO_ERROR;
  }
}

// deletes a file that may be missing; false = it is still there
bool drop(const char* name) {
  const int8_t there = Z2S_fileExists(name);
  if (there == 0) return true;
  return there > 0 && Z2S_deleteFile(name);
}

// The values a script stored (z2s.storage, S3 only) go with its place, and so do
// its settings. On a C6 the settings are in the script's text (web/lua_library.js).
#if Z2S_LUA_LEAN
void storageForget(uint8_t) {}
void storageMove(uint8_t, uint8_t) {}
void settingsCopy(uint8_t, uint8_t) {}
uint8_t settingsFlags(const char* text, size_t len) {
  return std::string_view(text, len).find("z2s.settings") != std::string_view::npos ? HAS_SETTINGS : 0;
}
#else
void storageForget(uint8_t slot) {
  Z2S_LuaStorage::forget(slot);
  Z2S_LuaSettings::forget(slot);
}
void settingsCopy(uint8_t from, uint8_t to) { Z2S_LuaSettings::copy(from, to); }
uint8_t settingsFlags(const char* text, size_t len) {
  if (!Z2S_LuaSettings::mentionedIn(text, len)) return 0;
#if defined(USE_TFT_DISPLAY)
  if (Z2S_luaHasDisplayFields(text)) return HAS_SETTINGS | HAS_TFT;
#endif
  return HAS_SETTINGS;
}
void storageMove(uint8_t from, uint8_t to) { Z2S_LuaStorage::move(from, to); }
#endif

/*****************************************************************************/
// Hash of a text file read in pieces
/*****************************************************************************/

struct HashCtx { size_t len; uint32_t fnv; };

bool hashFile(void* ctx, Z2S_FsReadFn read, void* rctx, size_t size) {
  HashCtx* h = static_cast<HashCtx*>(ctx);
  h->len = size;
  h->fnv = fnv1a(nullptr, 0);
  uint8_t buf[256];
  size_t  left = size;
  while (left > 0) {
    size_t n = read(rctx, buf, sizeof(buf));
    if (n == 0) return false;
    h->fnv = fnv1a(buf, n, h->fnv);
    left  -= n;
  }
  return true;
}

Z2S_FsLoadResult hashOf(const char* file, HashCtx& h) {
  h = {0, 0};
  return Z2S_loadFileWithCRCStream(file, hashFile, &h);
}

}  // namespace

/*****************************************************************************/
// Text
/*****************************************************************************/

void Text::reset() {
  if (_block) heap_caps_free(_block);
  _block = _text = nullptr;
  _len   = 0;
}

char* Text::release(char*& block) {
  char* text = _text;
  block  = _block;
  _block = _text = nullptr;
  _len   = 0;
  return text;
}

/*****************************************************************************/
// Work on the files; the lock is held
/*****************************************************************************/

struct Impl {
  // whole payload of a CRC file; the text starts after 'skip' bytes
  static Res loadFile(const char* file, size_t skip, Text& out) {
    out.reset();
    Z2S_FsLoadResult st = Z2S_FsLoadResult::IO_ERROR;
    const size_t size = Z2S_getFileSizeWithCRC(file, &st);
    if (st != Z2S_FsLoadResult::OK) return fromFs(st);
    if (size <= skip || size - skip > s->max_script) return Res::DAMAGED;
    out._block = static_cast<char*>(heap_caps_malloc(size + 1, Z2S_LUA_MALLOC_CAPS));
    if (!out._block) return Res::NO_MEMORY;
    st = Z2S_loadFileWithCRCEx(file, reinterpret_cast<uint8_t*>(out._block), size);
    if (st != Z2S_FsLoadResult::OK) {
      out.reset();
      return fromFs(st);
    }
    out._block[size] = '\0';
    out._text = out._block + skip;
    out._len  = size - skip;
    return Res::OK;
  }

  static Res loadSlot(uint8_t slot, Text& out) {
    if (!valid(slot) || !at(slot).used) return Res::NOT_FOUND;
    Res r = loadFile(SlotFile(slot).name, sizeof(LibHeader), out);
    if (r != Res::OK) return r;
    LibHeader h;
    memcpy(&h, out._block, sizeof(h));
    if (h.magic != LIB_MAGIC || h.text_len != out._len) {
      out.reset();
      return Res::DAMAGED;
    }
    return Res::OK;
  }

  static Res writeSlot(uint8_t slot, const char* name, const char* text, size_t len) {
    LibHeader h = {};
    h.magic    = LIB_MAGIC;
    h.version  = 1;
    h.text_len = len;
    h.text_fnv = fnv1a(text, len);
    h.flags    = settingsFlags(text, len);
    snprintf(h.name, sizeof(h.name), "%s", name);
    const Z2S_FsPart parts[] = {{&h, sizeof(h)}, {text, len}};
    if (!Z2S_saveFilePartsWithCRC(SlotFile(slot).name, parts, 2)) return Res::IO_ERROR;
    Entry& e  = at(slot);
    e.used    = true;
    e.damaged = false;
    e.settings = h.flags & HAS_SETTINGS;
    e.tft      = h.flags & HAS_TFT;
    e.len     = len;
    e.fnv     = h.text_fnv;
    memcpy(e.name, h.name, sizeof(e.name));
    return Res::OK;
  }

  // Room for the new file next to the old one, and the reserve afterwards.
  // A script that doesn't grow may always be saved, as long as it fits.
  static Res roomFor(size_t new_len, size_t old_len, bool has_old) {
    const size_t free_now = fsFree();
    const size_t need     = blocks(new_len + sizeof(LibHeader));
    const size_t old_size = has_old ? blocks(old_len + sizeof(LibHeader)) : 0;
    if (free_now < need + 2 * FS_BLOCK) return Res::NO_SPACE;
    if (has_old && need <= old_size) return Res::OK;
    return (free_now + old_size >= need + fsReserve()) ? Res::OK : Res::NO_SPACE;
  }

  static uint8_t findName(const char* name) {
    for (uint8_t i = 1; i <= SLOTS; ++i) {
      if (at(i).used && strcmp(at(i).name, name) == 0) return i;
    }
    return 0;
  }

  static uint8_t findText(size_t len, uint32_t fnv) {
    for (uint8_t i = 1; i <= SLOTS; ++i) {
      if (at(i).used && !at(i).damaged && at(i).len == len && at(i).fnv == fnv) return i;
    }
    return 0;
  }

  static Res add(const char* name, const char* text, size_t len, uint8_t& slot) {
    if (len == 0 || len > s->max_script) return Res::BAD_SIZE;
    if (!validName(name)) return Res::BAD_NAME;
    if (findName(name))   return Res::NAME_TAKEN;
    uint8_t free_slot = 0;
    for (uint8_t i = 1; i <= SLOTS && !free_slot; ++i) {
      if (!at(i).used) free_slot = i;
    }
    if (!free_slot) return Res::FULL;
    Res r = roomFor(len, 0, false);
    if (r == Res::OK) storageForget(free_slot);       // nothing from an earlier script
    if (r == Res::OK) r = writeSlot(free_slot, name, text, len);
    if (r == Res::OK) slot = free_slot;
    return r;
  }

  // remembers that the running script is the one of this slot
  static bool writeActive(uint8_t slot) {
    ActiveRecord a = {};
    a.magic    = ACTIVE_MAGIC;
    a.slot     = slot;
    a.text_len = s->run.len;
    a.text_fnv = s->run.fnv;
    if (!Z2S_saveFileWithCRC(ACTIVE_FILE, reinterpret_cast<const uint8_t*>(&a),
                             sizeof(a))) {
      // the start-up check finds the slot by its text, if that is still the same
      log_w("[LUA] could not save which script is running");
      return false;
    }
    return true;
  }

  static bool inList(uint8_t slot) {
    return memchr(s->merged, slot, s->merged_n) != nullptr;
  }

  // writes the list as it will be with <first> as the running script
  static bool writeMerged(uint8_t first, uint8_t from) {
    if (s->merged_n == 0) return drop(MERGED_FILE);
    MergedRecord m = {};
    m.magic = MERGED_MAGIC;
    m.from  = from;
    m.slots[m.count++] = first;
    for (uint8_t i = 0; i < s->merged_n; ++i)
      if (s->merged[i] != first) m.slots[m.count++] = s->merged[i];
    return Z2S_saveFileWithCRC(MERGED_FILE, reinterpret_cast<const uint8_t*>(&m), sizeof(m));
  }

  static bool clearMerged() {
    if (!drop(MERGED_FILE)) return false;
    for (uint8_t i = 0; i < s->merged_n; ++i) drop(CacheFile(s->merged[i]).name);
    s->merged_n = 0;
    return true;
  }

  static void dropFromList(uint8_t slot) {
    uint8_t n = 0;
    for (uint8_t i = 0; i < s->merged_n; ++i)
      if (s->merged[i] != slot) s->merged[n++] = s->merged[i];
    s->merged_n = n;
  }

  // after checkRunning()
  static void loadMerged() {
    MergedRecord m = {};
    s->merged_n = 0;
    const bool ok = Z2S_loadFileWithCRCEx(MERGED_FILE, reinterpret_cast<uint8_t*>(&m),
                                          sizeof(m)) == Z2S_FsLoadResult::OK &&
                    m.magic == MERGED_MAGIC && m.count >= 1 && m.count <= SLOTS + 1 &&
                    s->run.exists && (m.slots[0] == s->run.slot || m.from == s->run.slot);
    for (uint8_t i = 0; ok && i < m.count; ++i) {
      const uint8_t slot = m.slots[i];
      if (valid(slot) && at(slot).used && slot != s->run.slot && !inList(slot))
        s->merged[s->merged_n++] = slot;
    }
    if (!s->merged_n) drop(MERGED_FILE);      // none, or another script was started since
    char tmp[32];                             // left by a power cut
    snprintf(tmp, sizeof(tmp), "%s.tmp", MERGED_FILE);
    drop(tmp);
    for (uint8_t i = 1; i <= SLOTS; ++i) {
      const CacheFile f(i);
      if (!inList(i)) drop(f.name);
      snprintf(tmp, sizeof(tmp), "%s.tmp", f.name);
      drop(tmp);
    }
  }

  static bool writeRunning(const char* text, size_t len, bool keep_backup) {
    if (!Z2S_saveFileWithCRCAndBackup(
            RUNNING_FILE, reinterpret_cast<const uint8_t*>(text), len,
            keep_backup ? RUNNING_BAK : nullptr)) {
      return false;
    }
    s->run.exists = true;
    s->run.len    = len;
    s->run.fnv    = fnv1a(text, len);
    return true;
  }

  // adds the running script to the library under a free name
  static Res keepRunning() {
    Text t;
    Res r = loadFile(RUNNING_FILE, 0, t);
    if (r != Res::OK) return r;
    char name[NAME_CAP];
    for (unsigned n = 1; ; ++n) {
      if (n == 1) snprintf(name, sizeof(name), "My script");
      else        snprintf(name, sizeof(name), "My script %u", n);
      if (!findName(name)) break;
    }
    uint8_t slot = 0;
    r = add(name, t.c_str(), t.size(), slot);
    if (r != Res::OK) return r;
    if (s->merged_n) writeMerged(slot, 0);
    s->run.slot = slot;
    writeActive(slot);
    storageMove(0, slot);
    log_i("[LUA] running script added to the library as \"%s\"", name);
    return Res::OK;
  }

  static bool scan() {
    for (uint8_t i = 1; i <= SLOTS; ++i) {
      const SlotFile f(i);
      Entry& e = at(i);
      e = {};
      char tmp[32];
      snprintf(tmp, sizeof(tmp), "%s.tmp", f.name);   // left by a power cut
      drop(tmp);
      Z2S_FsLoadResult st = Z2S_FsLoadResult::IO_ERROR;
      const size_t size = Z2S_getFileSizeWithCRC(f.name, &st);
      if (st == Z2S_FsLoadResult::NOT_FOUND) continue;
      if (st == Z2S_FsLoadResult::MUTEX_TIMEOUT) return false;
      LibHeader h = {};
      char path[48];
      snprintf(path, sizeof(path), "/z2s_gateway/%s", f.name);
      e.used = true;
      if (st == Z2S_FsLoadResult::OK && size > sizeof(h) &&
          Z2S_loadBufferFromFile(path, FS_HEADER, sizeof(h),
                                 reinterpret_cast<uint8_t*>(&h)) == sizeof(h) &&
          h.magic == LIB_MAGIC && h.text_len == size - sizeof(h)) {
        h.name[NAME_CAP - 1] = '\0';
        e.len = h.text_len;
        e.fnv = h.text_fnv;
        e.settings = h.flags & HAS_SETTINGS;
        e.tft = h.flags & HAS_TFT;
        memcpy(e.name, h.name, sizeof(e.name));
      } else {
        e.damaged = true;   // shown in the list, can be deleted
      }
      if (!validName(e.name)) {
        snprintf(e.name, sizeof(e.name), "Script %u", static_cast<unsigned>(i));
      }
    }
    char tmp[32];
    snprintf(tmp, sizeof(tmp), "%s.tmp", RUNNING_FILE);
    drop(tmp);
    return true;
  }

  static bool restoreFrom(uint8_t slot) {
    Text t;
    if (loadSlot(slot, t) != Res::OK) return false;
    if (!writeRunning(t.c_str(), t.size(), /*keep_backup=*/false)) return false;
    s->run.slot = slot;
    writeActive(slot);
    log_w("[LUA] running script restored from the library (\"%s\")", at(slot).name);
    return true;
  }

  // What runs, and which slot it is. false = the file system was busy.
  static bool checkRunning() {
    s->run = {};
    ActiveRecord a = {};
    Z2S_FsLoadResult ast = Z2S_loadFileWithCRCEx(
        ACTIVE_FILE, reinterpret_cast<uint8_t*>(&a), sizeof(a));
    if (ast == Z2S_FsLoadResult::MUTEX_TIMEOUT) return false;
    const bool known = ast == Z2S_FsLoadResult::OK && a.magic == ACTIVE_MAGIC &&
                       valid(a.slot) && at(a.slot).used;

    HashCtx h;
    Z2S_FsLoadResult st = hashOf(RUNNING_FILE, h);
    if (st == Z2S_FsLoadResult::MUTEX_TIMEOUT || st == Z2S_FsLoadResult::IO_ERROR) return false;
    if (st != Z2S_FsLoadResult::OK || h.len == 0) {
      // Missing or damaged: the same text from the library, then the .bak (the
      // engine restores that), then whatever version the library has.
      if (known && at(a.slot).len == a.text_len && at(a.slot).fnv == a.text_fnv &&
          restoreFrom(a.slot)) {
        return true;
      }
      if (hashOf(RUNNING_BAK, h) != Z2S_FsLoadResult::OK || h.len == 0) {
        if (known) restoreFrom(a.slot);
        return true;
      }
      // the .bak is an older version of the same script
      s->run = {true, known ? a.slot : findText(h.len, h.fnv),
                static_cast<uint32_t>(h.len), h.fnv};
      if (s->run.slot) writeActive(s->run.slot);
      return true;
    }

    s->run = {true, 0, static_cast<uint32_t>(h.len), h.fnv};
    if (known && a.text_len == h.len && a.text_fnv == h.fnv) {
      s->run.slot = a.slot;
    } else {
      // power cut between the script and the record, or a script saved by
      // older firmware: known only if the library has exactly this text
      s->run.slot = findText(h.len, h.fnv);
      if (s->run.slot) writeActive(s->run.slot);
    }
    return true;
  }

  // The slot's script becomes the running one. 'merged' stays as it is.
  static Res start(uint8_t slot) {
    if (at(slot).damaged) return Res::DAMAGED;
    const bool same_script = s->run.exists && s->run.slot == slot;
    if (same_script && s->run.len == at(slot).len && s->run.fnv == at(slot).fnv &&
        Z2S_fileExists(RUNNING_FILE) > 0) {
      return Res::OK;                                 // already there: no flash write
    }
    if (s->run.exists && s->run.slot == 0 && Z2S_fileExists(RUNNING_FILE) != 0) {
      if (keepRunning() != Res::OK) return Res::KEEP_FAILED;
    }

    Text t;
    Res r = loadSlot(slot, t);
    if (r != Res::OK) return r;
    if (fsFree() < blocks(t.size()) + RUN_MARGIN) return Res::NO_SPACE;
    if (!same_script) {
      // the scripts merged with the one before: this one runs alone, or it was
      // in the list and takes the first place
      if (inList(slot) ? !writeMerged(slot, s->run.slot) : !clearMerged()) return Res::IO_ERROR;
      // its predecessor must not come back from the .bak
      if (!drop(RUNNING_BAK)) return Res::IO_ERROR;
    }
    if (!writeRunning(t.c_str(), t.size(), /*keep_backup=*/same_script)) return Res::IO_ERROR;
    s->run.slot = slot;
    dropFromList(slot);
    if (!s->merged_n) drop(MERGED_FILE);              // it was the last one of a set
    writeActive(slot);
    return Res::OK;
  }
};

/*****************************************************************************/
// Public functions
/*****************************************************************************/

const char* resText(Res r) {
  switch (r) {
    case Res::OK:          return "OK";
    case Res::BUSY:        return "Busy, try again";
    case Res::NO_MEMORY:   return "Not enough free gateway memory";
    case Res::NO_SPACE:    return "Not enough free space on the gateway, delete a script first";
    case Res::FULL:        return "The library is full, delete a script first";
    case Res::NOT_FOUND:   return "No such script";
    case Res::DAMAGED:     return "The saved script is damaged";
    case Res::BAD_NAME:    return "Name: 1 to 31 bytes, no control characters";
    case Res::NAME_TAKEN:  return "There is already a script with this name";
    case Res::IS_RUNNING:  return "This script is running";
    case Res::KEEP_FAILED: return "The running script is not in the library and could not be "
                                  "added: free a place or some space first";
    case Res::NOT_MERGED:  return "This script is not merged with another one";
    case Res::BAD_SIZE:    return "The script is empty or too long";
    default:               return "Writing to the file system failed";
  }
}

bool validName(const char* name) {
  if (!name || !name[0]) return false;
  const size_t len = strnlen(name, NAME_CAP);
  if (len >= NAME_CAP || name[0] == ' ' || name[len - 1] == ' ') return false;
  // well-formed UTF-8 without control characters: the list goes out as JSON
  for (size_t i = 0; i < len;) {
    const uint8_t c = static_cast<uint8_t>(name[i]);
    size_t n;
    if (c < 0x20 || c == 0x7F)      return false;
    else if (c < 0x80)              n = 1;
    else if (c >= 0xC2 && c < 0xE0) n = 2;
    else if (c >= 0xE0 && c < 0xF0) n = 3;
    else if (c >= 0xF0 && c < 0xF5) n = 4;
    else                            return false;
    if (i + n > len) return false;
    for (size_t k = 1; k < n; ++k) {
      if ((static_cast<uint8_t>(name[i + k]) & 0xC0) != 0x80) return false;
    }
    i += n;
  }
  return true;
}

size_t fsFree() {
  if (!Z2S_lockFs()) return 0;
  const size_t total = LittleFS.totalBytes(), used = LittleFS.usedBytes();
  Z2S_unlockFs();
  return total > used ? total - used : 0;
}

size_t fsReserve() {
  // the running copy is written next to the old one
  const size_t run = s ? blocks(s->max_script) + 2 * RUN_MARGIN : 0;
  return run > FS_RESERVE ? run : FS_RESERVE;
}

void begin(size_t max_script_bytes) {
  if (s_ready) return;
  if (!s_mtx) s_mtx = xSemaphoreCreateMutexStatic(&s_mtx_buf);
  if (!s) s = static_cast<State*>(heap_caps_calloc(1, sizeof(State), Z2S_LUA_MALLOC_CAPS));
  if (!s || !s_mtx) {
    log_e("[LUA] no memory for the script library");
    return;
  }
  s->max_script = max_script_bytes;
  if (!Impl::scan() || !Impl::checkRunning()) {
    log_e("[LUA] script library not available: file system busy");
    return;
  }
#if !Z2S_LUA_LEAN
  uint32_t used_slots = 0;
  for (uint8_t i = 1; i <= SLOTS; ++i) if (at(i).used) used_slots |= 1UL << i;
  Z2S_LuaStorage::begin(used_slots, s->run.exists, s->run.slot);
  Z2S_LuaSettings::begin(used_slots);
#endif
  bool empty = true;
  for (const Entry& e : s->slots) empty = empty && !e.used;
  if (empty && s->run.exists && Z2S_fileExists(RUNNING_FILE) > 0) {
    // first start with a library
    Res r = Impl::keepRunning();
    if (r != Res::OK) log_w("[LUA] script not added to the library: %s", resText(r));
  }
  Impl::loadMerged();
  s_ready = true;
}

CacheFile::CacheFile(uint8_t slot) {
  snprintf(name, sizeof(name), "lua_bc_%02u.bc", static_cast<unsigned>(slot));
}

bool overview(Overview& out) {
  Lock lock(0);
  if (!lock) return false;
  out.run      = s->run;
  out.merged_n = s->merged_n;
  memcpy(out.merged, s->merged, sizeof(out.merged));
  memcpy(out.slots, s->slots, sizeof(out.slots));
  return true;
}

bool entry(uint8_t slot, Entry& out) {
  Lock lock;
  if (!lock || !valid(slot)) return false;
  out = at(slot);
  return true;
}

bool running(Running& out) {
  Lock lock;
  if (!lock) return false;
  out = s->run;
  return true;
}

Res save(uint8_t slot, const char* text, size_t len) {
  Lock lock;
  if (!lock) return Res::BUSY;
  if (!valid(slot) || !at(slot).used) return Res::NOT_FOUND;
  if (!text || len == 0 || len > s->max_script) return Res::BAD_SIZE;
  const Entry old = at(slot);
  if (!old.damaged && old.len == len && old.fnv == fnv1a(text, len) &&
      (old.settings ? HAS_SETTINGS : 0) + (old.tft ? HAS_TFT : 0) == settingsFlags(text, len)) {
    return Res::OK;                                   // nothing changed
  }
  Res r = Impl::roomFor(len, old.len, !old.damaged);
  return r == Res::OK ? Impl::writeSlot(slot, old.name, text, len) : r;
}

Res add(const char* name, const char* text, size_t len, uint8_t& slot) {
  Lock lock;
  if (!lock) return Res::BUSY;
  if (!text) return Res::BAD_SIZE;
  return Impl::add(name, text, len, slot);
}

Res load(uint8_t slot, Text& out) {
  Lock lock;
  if (!lock) return Res::BUSY;
  return slot == 0 ? Impl::loadFile(RUNNING_FILE, 0, out) : Impl::loadSlot(slot, out);
}

Res rename(uint8_t slot, const char* name) {
  Lock lock;
  if (!lock) return Res::BUSY;
  if (!valid(slot) || !at(slot).used) return Res::NOT_FOUND;
  if (!validName(name)) return Res::BAD_NAME;
  const uint8_t other = Impl::findName(name);
  if (other == slot && !at(slot).damaged) return Res::OK;
  if (other && other != slot) return Res::NAME_TAKEN;
  Text t;
  Res r = Impl::loadSlot(slot, t);                    // the name is in the file
  if (r == Res::OK) r = Impl::roomFor(t.size(), t.size(), true);
  return r == Res::OK ? Impl::writeSlot(slot, name, t.c_str(), t.size()) : r;
}

Res copy(uint8_t slot, const char* name, uint8_t& new_slot) {
  Lock lock;
  if (!lock) return Res::BUSY;
  Text t;
  Res r = slot == 0 ? Impl::loadFile(RUNNING_FILE, 0, t) : Impl::loadSlot(slot, t);
  if (r != Res::OK) return r;
  r = Impl::add(name, t.c_str(), t.size(), new_slot);
  if (r == Res::OK && slot) settingsCopy(slot, new_slot);
  if (r == Res::OK && slot == 0 && s->run.slot == 0) {
    if (s->merged_n) Impl::writeMerged(new_slot, 0);
    s->run.slot = new_slot;                           // now it is in the library
    Impl::writeActive(new_slot);
    storageMove(0, new_slot);
  }
  return r;
}

Res remove(uint8_t slot) {
  Lock lock;
  if (!lock) return Res::BUSY;
  if (!valid(slot) || !at(slot).used) return Res::NOT_FOUND;
  if ((s->run.exists && s->run.slot == slot) || Impl::inList(slot)) return Res::IS_RUNNING;
  if (!drop(SlotFile(slot).name)) return Res::IO_ERROR;
  at(slot) = {};
  storageForget(slot);
  return Res::OK;
}

Res setRunning(uint8_t slot) {
  Lock lock;
  if (!lock) return Res::BUSY;
  if (!valid(slot) || !at(slot).used) return Res::NOT_FOUND;
  // one of the merged scripts: what runs, and with what, stays the same
  if (Impl::inList(slot)) {
    if (at(slot).damaged) return Res::DAMAGED;
    // all of them start again: the first one too with its saved text
    if (s->run.slot && at(s->run.slot).used && !at(s->run.slot).damaged) return Impl::start(s->run.slot);
    return Res::OK;
  }
  return Impl::start(slot);
}

Res merge(uint8_t slot) {
  Lock lock;
  if (!lock) return Res::BUSY;
  if (!valid(slot) || !at(slot).used || !s->run.exists) return Res::NOT_FOUND;
  if (at(slot).damaged) return Res::DAMAGED;
  if (s->run.slot == slot) return Res::IS_RUNNING;
  if (Impl::inList(slot)) return Res::OK;
  // every script of a set is in the library
  if (s->run.slot == 0 && Impl::keepRunning() != Res::OK) return Res::KEEP_FAILED;
  s->merged[s->merged_n++] = slot;
  if (Impl::writeMerged(s->run.slot, NO_SLOT)) return Res::OK;
  s->merged_n--;
  return Res::IO_ERROR;
}

Res unmerge(uint8_t slot) {
  Lock lock;
  if (!lock) return Res::BUSY;
  if (s->merged_n == 0) return Res::NOT_MERGED;
  if (s->run.slot == slot) {
    for (uint8_t i = 0; i < s->merged_n; ++i) {
      const uint8_t next = s->merged[i];
      if (at(next).damaged) continue;
      const Res r = Impl::start(next);
      if (r == Res::OK) drop(CacheFile(next).name);   // the running one has its own
      return r;
    }
    return Res::DAMAGED;
  }
  if (!Impl::inList(slot)) return Res::NOT_MERGED;
  Impl::dropFromList(slot);
  if (!Impl::writeMerged(s->run.slot, NO_SLOT)) {
    s->merged[s->merged_n++] = slot;
    return Res::IO_ERROR;
  }
  drop(CacheFile(slot).name);
  return Res::OK;
}

uint8_t merged(uint8_t (&slots)[SLOTS]) {
  Lock lock;
  if (!lock) return 0;
  memcpy(slots, s->merged, sizeof(slots));
  return s->merged_n;
}

bool isMerged(uint8_t slot) {
  Lock lock;
  return lock && s->merged_n && (Impl::inList(slot) || (s->run.exists && s->run.slot == slot));
}

Res saveRunning(const char* text, size_t len) {
  Lock lock;
  if (!lock) return Res::BUSY;
  if (!text || len == 0 || len > s->max_script) return Res::BAD_SIZE;
  uint8_t slot = s->run.exists ? s->run.slot : 0;
  if (slot) {
    const Entry old = at(slot);
    Res r = Impl::roomFor(len, old.len, !old.damaged);
    if (r == Res::OK) r = Impl::writeSlot(slot, old.name, text, len);
    if (r != Res::OK) return r;
  }
  if (!Impl::writeRunning(text, len, /*keep_backup=*/true)) return Res::IO_ERROR;
  s->run.slot = slot;
  if (slot) Impl::writeActive(slot);
  return Res::OK;
}

bool deleteRunning() {
  Lock lock;
  if (!lock) return false;
  if (!Impl::clearMerged()) return false;
  // The record goes last: until then a power cut leaves the script as it was
  const bool ok = drop(RUNNING_BAK) && drop(RUNNING_FILE) && drop(ACTIVE_FILE);
  if (ok) {
    if (s->run.slot == 0) storageForget(0);           // no library entry keeps it
    s->run = {};
  }
  return ok;
}

}  // namespace Z2S_LuaLib

#endif  // Z2S_ENABLE_LUA
