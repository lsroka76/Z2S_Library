#include "z2s_lua_settings.h"

#if Z2S_ENABLE_LUA && !Z2S_LUA_LEAN

#include <Arduino.h>
#include <cstdio>
#include <cstring>
#include <string_view>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <z2s_little_fs.h>
#include "z2s_lua_library.h"

namespace Z2S_LuaSettings {

namespace {

constexpr uint32_t MAGIC        = 0x46434C5AUL;   // "ZLCF"
constexpr size_t   FS_KEEP_FREE = 64 * 1024;      // for the gateway's own files

struct FileHeader {
  uint32_t magic;
  uint8_t  version;
  uint8_t  reserved[3];
};
static_assert(sizeof(FileHeader) == 8, "FileHeader is stored in flash");

struct Name {
  char s[28];
  explicit Name(uint8_t slot, const char* ext = "") {
    snprintf(s, sizeof(s), "lua_cf_%02u.z2s%s", static_cast<unsigned>(slot), ext);
  }
};

void drop(const char* name) {
  if (Z2S_fileExists(name) != 0) Z2S_deleteFile(name);
}

bool valid(uint8_t slot) { return slot >= 1 && slot <= Z2S_LuaLib::SLOTS; }

struct Bank {
  volatile uint8_t slot = NO_SLOT;
  volatile bool    used = false;
  volatile bool    live = false;
};
constexpr uint8_t BANKS = Z2S_LuaLib::SLOTS + 1;
Bank s_banks[BANKS];

}  // namespace

static SemaphoreHandle_t mutex() {
  static StaticSemaphore_t buf;
  static SemaphoreHandle_t m = xSemaphoreCreateMutexStatic(&buf);
  return m;
}
Lock::Lock()  { xSemaphoreTake(mutex(), portMAX_DELAY); }
Lock::~Lock() { xSemaphoreGive(mutex()); }

bool mentionedIn(const char* text, size_t len) {
  return std::string_view(text, len).find("z2s.settings") != std::string_view::npos;
}

Load load(uint8_t slot, char* dst, size_t& len) {
  len = 0;
  dst[0] = '\0';
  if (!valid(slot)) return Load::NONE;
  const Name file(slot);
  Z2S_FsLoadResult st = Z2S_FsLoadResult::IO_ERROR;
  const size_t size = Z2S_getFileSizeWithCRC(file.s, &st);
  if (st == Z2S_FsLoadResult::NOT_FOUND) return Load::NONE;
  if (st == Z2S_FsLoadResult::CORRUPT)   return Load::DAMAGED;
  if (st != Z2S_FsLoadResult::OK)        return Load::FAILED;
  if (size <= sizeof(FileHeader) || size > sizeof(FileHeader) + MAX_JSON) return Load::DAMAGED;

  uint8_t* buf = static_cast<uint8_t*>(heap_caps_malloc(size, Z2S_LUA_MALLOC_CAPS));
  if (!buf) return Load::FAILED;
  st = Z2S_loadFileWithCRCEx(file.s, buf, size);
  Load r = st == Z2S_FsLoadResult::CORRUPT ? Load::DAMAGED : Load::FAILED;
  if (st == Z2S_FsLoadResult::OK) {
    FileHeader h;
    memcpy(&h, buf, sizeof(h));
    r = h.magic == MAGIC && h.version == 1 ? Load::OK : Load::DAMAGED;
    if (r == Load::OK) {
      len = size - sizeof(h);
      memcpy(dst, buf + sizeof(h), len);
      dst[len] = '\0';
    }
  }
  heap_caps_free(buf);
  return r;
}

const char* save(uint8_t slot, const char* json, size_t len) {
  if (!valid(slot)) return "add the script to the library first";
  if (len == 0 || len > MAX_JSON) return "the values are too long";
  if (Z2S_LuaLib::fsFree() < FS_KEEP_FREE) return "the gateway's file system is almost full";
  FileHeader h = {};
  h.magic   = MAGIC;
  h.version = 1;
  const Z2S_FsPart parts[] = {{&h, sizeof(h)}, {json, len}};
  return Z2S_saveFilePartsWithCRC(Name(slot).s, parts, 2) ? nullptr : "the file system refused";
}

void begin(uint32_t used_slots) {
  for (uint8_t i = 1; i <= Z2S_LuaLib::SLOTS; ++i) {
    drop(Name(i, ".tmp").s);                          // left by a power cut
    if (!((used_slots >> i) & 1)) drop(Name(i).s);
  }
}

void forget(uint8_t slot) {
  if (valid(slot)) drop(Name(slot).s);                // else begin() deletes it
}

void copy(uint8_t from, uint8_t to) {
  char* buf = static_cast<char*>(heap_caps_malloc(MAX_JSON + 1, Z2S_LUA_MALLOC_CAPS));
  if (!buf) return;
  size_t len;
  if (load(from, buf, len) == Load::OK && save(to, buf, len))
    log_w("[LUA] could not copy the script's settings");
  heap_caps_free(buf);
}

/*****************************************************************************/

void bind(uint8_t bank, uint8_t slot) {
  if (bank >= BANKS) return;
  s_banks[bank].used = false;
  s_banks[bank].live = false;
  s_banks[bank].slot = slot;
}

void unbind() {
  for (uint8_t i = 0; i < BANKS; ++i) bind(i, NO_SLOT);
}

uint8_t slotOf(uint8_t bank) { return bank < BANKS ? s_banks[bank].slot : NO_SLOT; }

int bankOf(uint8_t slot) {
  for (uint8_t i = 0; i < BANKS; ++i)
    if (slot != NO_SLOT && s_banks[i].slot == slot) return i;
  return -1;
}

void setUsed(uint8_t bank)            { if (bank < BANKS) s_banks[bank].used = true; }
void setLive(uint8_t bank, bool live) { if (bank < BANKS) s_banks[bank].live = live; }

bool used(uint8_t slot) { const int b = bankOf(slot); return b >= 0 && s_banks[b].used; }
bool live(uint8_t slot) {
  const int b = bankOf(slot);
  return b >= 0 && s_banks[b].used && s_banks[b].live;
}

}  // namespace Z2S_LuaSettings

#endif
