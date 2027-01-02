// ============================================================================
// Z2S TFT - store of the uploaded pictures (LittleFS -> PSRAM). No LVGL.
//
// Writing 300 KB to flash takes seconds, so loopTask does it (and reading) in
// steps, one per loop() pass, and lets go of the file system in between.
//
// Also builds on the host simulator (TFT_HOST_SIM), with files in RAM.
// ============================================================================

#include "tft_images.h"

#if defined(USE_TFT_DISPLAY)

#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <atomic>
#include <new>

static constexpr uint32_t IMG_MAGIC   = 0x31474D49UL;   // "IMG1"
static constexpr size_t   WRITE_STEP  = 8 * 1024;       // two flash sectors
static constexpr size_t   READ_STEP   = 32 * 1024;
static constexpr size_t   FS_RESERVE  = 256 * 1024;     // left for everything else
static constexpr size_t   FS_LARGE    = 3500 * 1024;    // file system of a board with 16 MB of flash ...
static constexpr size_t   FS_RESERVE_LARGE = 512 * 1024;   // ... saving a 256 KB Lua script takes 290 KB
// left free in PSRAM: saving a 64 KB Lua script takes 448 KB for a moment (256 KB scripts:
// 1.8 MB, but only with 8 MB of PSRAM, where RAM_ROOMY keeps them)
static constexpr size_t   RAM_RESERVE = 450 * 1024;
static constexpr size_t   RAM_ROOMY   = 2048 * 1024;    // with so much free, loaded pictures stay
static constexpr uint32_t KEEP_MS     = 10000;          // otherwise until somebody took them
static constexpr uint32_t RETRY_MS    = 30000;          // after a failure
static constexpr const char TMP_FILE[] = "tft_img.tmp";

struct TftImageHeader {
  uint32_t magic;
  uint16_t w, h;
  uint8_t  alpha;
  uint8_t  reserved[3];
  uint32_t crc;                            // of the pixels
  char     name[TFT_IMG_NAME_LEN];
};
static_assert(sizeof(TftImageHeader) == 32, "TftImageHeader size mismatch");

static void fileName(char* dst, size_t cap, uint8_t slot) {
  snprintf(dst, cap, "tft_img_%u.z2s", slot);
}

// ---------------------------------------------------------------------------
// Platform
// ---------------------------------------------------------------------------
#if defined(TFT_HOST_SIM)

#include <stdlib.h>
#include <map>
#include <string>
#include <vector>

uint32_t tftSimMs();                                       // sim_main.cpp
size_t   g_sim_img_ram = 4096 * 1024;                      // "free PSRAM", set by the simulator
size_t   g_sim_img_fs  = 3000 * 1024;
size_t   g_sim_img_fs_total = 1536 * 1024;                 // 8 MB of flash
static std::map<std::string, std::vector<uint8_t>> s_files;

#define IMG_LOCK()   do {} while (0)
#define IMG_UNLOCK() do {} while (0)
#define log_e(...)   do { printf("  " __VA_ARGS__); printf("\n"); } while (0)
#define log_i(...)   do {} while (0)

static uint32_t msNow()       { return tftSimMs(); }
static size_t   ramFree()     { return g_sim_img_ram; }
static size_t   ramLargest()  { return g_sim_img_ram; }
static size_t   fsFree()      { return g_sim_img_fs; }
static size_t   fsTotal()     { return g_sim_img_fs_total; }
uint8_t* tftImageAlloc(size_t n) { return static_cast<uint8_t*>(malloc(n)); }
void     tftImageFree(void* p)   { free(p); }

static uint32_t crcAdd(uint32_t crc, const uint8_t* p, size_t n) {
  crc = ~crc;
  while (n--) {
    crc ^= *p++;
    for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xEDB88320UL & (0U - (crc & 1U)));
  }
  return ~crc;
}
static bool fsAppend(const char* name, const uint8_t* p, size_t n, bool first) {
  auto& f = s_files[name];
  if (first) f.clear();
  f.insert(f.end(), p, p + n);
  return true;
}
static size_t fsRead(const char* name, size_t off, uint8_t* dst, size_t n) {
  auto it = s_files.find(name);
  if (it == s_files.end() || off >= it->second.size()) return 0;
  n = std::min(n, it->second.size() - off);
  memcpy(dst, it->second.data() + off, n);
  return n;
}
static bool fsRename(const char* from, const char* to) {
  s_files[to] = s_files[from];
  s_files.erase(from);
  return true;
}
static bool fsDelete(const char* name) { return s_files.erase(name) != 0; }

#else

#include <Arduino.h>
#include <LittleFS.h>
#include <esp_heap_caps.h>
#include <esp_rom_crc.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <z2s_little_fs.h>

static SemaphoreHandle_t imgMutex() {
  static StaticSemaphore_t buf;
  static SemaphoreHandle_t m = xSemaphoreCreateMutexStatic(&buf);
  return m;
}
#define IMG_LOCK()   xSemaphoreTake(imgMutex(), portMAX_DELAY)
#define IMG_UNLOCK() xSemaphoreGive(imgMutex())

static uint32_t msNow()      { return millis(); }
static size_t   ramFree()    { return heap_caps_get_free_size(MALLOC_CAP_SPIRAM); }
static size_t   ramLargest() { return heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM); }
uint8_t* tftImageAlloc(size_t n) {
  return static_cast<uint8_t*>(heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
}
void tftImageFree(void* p) { heap_caps_free(p); }

static uint32_t crcAdd(uint32_t crc, const uint8_t* p, size_t n) {
  return esp_rom_crc32_le(crc, p, n);
}
static size_t fsFree() {
  if (!Z2S_lockFs()) return 0;
  const size_t total = LittleFS.totalBytes(), used = LittleFS.usedBytes();
  Z2S_unlockFs();
  return total > used ? total - used : 0;
}
static size_t fsTotal() {
  if (!Z2S_lockFs()) return 0;
  const size_t total = LittleFS.totalBytes();
  Z2S_unlockFs();
  return total;
}
static bool fsAppend(const char* name, const uint8_t* p, size_t n, bool first) {
  return Z2S_appendFile(name, p, n, first);
}
static size_t fsRead(const char* name, size_t off, uint8_t* dst, size_t n) {
  char path[48];
  snprintf(path, sizeof(path), "/z2s_gateway/%s", name);
  return Z2S_loadBufferFromFile(path, off, n, dst);
}
static bool fsRename(const char* from, const char* to) { return Z2S_renameFile(from, to); }
static bool fsDelete(const char* name) { return Z2S_deleteFile(name); }

#endif

// ---------------------------------------------------------------------------
// State, under the lock unless noted
// ---------------------------------------------------------------------------
struct Slot {
  TftImageInfo                  info;               // w = 0: empty
  uint32_t                      crc = 0;
  TftImageState                 failed = TFT_IMG_LOADING;   // NO_MEMORY / DAMAGED, LOADING = no
  uint32_t                      failed_at = 0;
  bool                          wanted = false;
  std::weak_ptr<const TftImage> in_use;
  TftImagePtr                   keep;               // holds it although nobody shows it
  uint32_t                      keep_since = 0;
};

static Slot                  s_slots[TFT_IMAGES_MAX];
static uint16_t              s_delete = 0;          // bit n = slot n
static uint8_t*              s_up_px = nullptr;     // waiting or being saved
static TftImageInfo          s_up;
static const char*           s_error = "";
static std::atomic<uint32_t> s_changes{0};
static std::atomic<bool>     s_large{false};        // FS_LARGE, set once by tftImagesBegin()

// loopTask only
static struct {
  uint8_t   slot = 0;                               // 0 = nothing to do
  bool      load = false;
  size_t    off = 0, size = 0;
  uint32_t  crc = 0;
  TftImage* img = nullptr;                          // load
} s_job;

TftImage::~TftImage() { tftImageFree(px); }

static inline bool slotOk(uint8_t slot) { return slot >= 1 && slot <= TFT_IMAGES_MAX; }

static bool nameOk(const char* s) {
  if (!s[0]) return false;
  for (; *s; ++s) {
    if (!((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') || *s == '_' || *s == '-')) return false;
  }
  return true;
}

static bool sizeOk(const TftImageInfo& i) {
  return i.w >= 1 && i.h >= 1 && i.w <= TFT_IMG_MAX_W && i.h <= TFT_IMG_MAX_H;
}

// Slot of that name, else a free one, 0 = all taken. Lock held.
static uint8_t slotFor(const char* name) {
  uint8_t spare = 0;
  for (uint8_t i = 0; i < TFT_IMAGES_MAX; ++i) {
    if (!s_slots[i].info.w) { if (!spare) spare = i + 1; }
    else if (strcmp(s_slots[i].info.name, name) == 0) return i + 1;
  }
  return spare;
}

// Lock held
static size_t usedBytes() {
  size_t n = 0;
  for (const Slot& s : s_slots) if (s.info.w) n += s.info.bytes();
  return n;
}

static size_t maxTotal() { return s_large ? TFT_IMG_MAX_TOTAL_LARGE : TFT_IMG_MAX_TOTAL; }

static bool ramFor(size_t n) { return ramLargest() >= n && ramFree() >= n + RAM_RESERVE; }

// ---------------------------------------------------------------------------
// loopTask
// ---------------------------------------------------------------------------
void tftImagesBegin() {
  fsDelete(TMP_FILE);                               // power lost while saving
  uint8_t n = 0;
  for (uint8_t i = 0; i < TFT_IMAGES_MAX; ++i) {
    char name[24];
    fileName(name, sizeof(name), i + 1);
    TftImageHeader h;
    if (fsRead(name, 0, reinterpret_cast<uint8_t*>(&h), sizeof(h)) != sizeof(h)) continue;
    h.name[sizeof(h.name) - 1] = '\0';
    TftImageInfo info;
    info.w = h.w;
    info.h = h.h;
    info.alpha = h.alpha != 0;
    memcpy(info.name, h.name, sizeof(info.name));
    if (h.magic != IMG_MAGIC || !sizeOk(info) || !nameOk(info.name)) {
      log_e("[TFT] %s is not a picture", name);
      continue;
    }
    IMG_LOCK();
    s_slots[i].info = info;
    s_slots[i].crc = h.crc;
    IMG_UNLOCK();
    ++n;
  }
  s_large = fsTotal() >= FS_LARGE;                  // mounted by now
  if (n) log_i("[TFT] %u pictures", n);
}

static void uploadDone(const char* error) {
  if (error[0]) {
    fsDelete(TMP_FILE);
    log_e("[TFT] picture not stored: %s", error);
  }
  IMG_LOCK();
  uint8_t* px = s_up_px;
  s_up_px = nullptr;
  s_error = error;
  IMG_UNLOCK();
  tftImageFree(px);
  s_job.slot = 0;
}

static void startSave() {
  // px and info stay as they are until uploadDone()
  IMG_LOCK();
  const uint8_t slot = slotFor(s_up.name);
  IMG_UNLOCK();
  if (!slot) { uploadDone("All picture slots are taken"); return; }
  const size_t size = s_up.bytes();
  if (fsFree() < size + (s_large ? FS_RESERVE_LARGE : FS_RESERVE)) { uploadDone("Not enough space in the file system"); return; }

  TftImageHeader h = {};
  h.magic = IMG_MAGIC;
  h.w = s_up.w;
  h.h = s_up.h;
  h.alpha = s_up.alpha ? 1 : 0;
  h.crc = crcAdd(0, s_up_px, size);
  memcpy(h.name, s_up.name, sizeof(h.name));
  s_job.slot = slot;
  s_job.load = false;
  s_job.off  = 0;
  s_job.size = size;
  s_job.crc  = h.crc;
  if (!fsAppend(TMP_FILE, reinterpret_cast<const uint8_t*>(&h), sizeof(h), true)) {
    uploadDone("Writing the file failed");
  }
}

static void stepSave() {
  if (s_job.off < s_job.size) {
    const size_t n = std::min(WRITE_STEP, s_job.size - s_job.off);
    if (!fsAppend(TMP_FILE, s_up_px + s_job.off, n, false)) {
      uploadDone("Writing the file failed");
      return;
    }
    s_job.off += n;
    return;
  }
  char name[24];
  fileName(name, sizeof(name), s_job.slot);
  if (!fsRename(TMP_FILE, name)) { uploadDone("Writing the file failed"); return; }
  IMG_LOCK();
  Slot& s = s_slots[s_job.slot - 1];
  s = Slot();
  s.info = s_up;
  s.crc = s_job.crc;
  IMG_UNLOCK();
  uploadDone("");
  s_changes.fetch_add(1, std::memory_order_release);
}

static void runDelete(uint8_t slot) {
  char name[24];
  fileName(name, sizeof(name), slot);
  const bool gone = fsDelete(name);
  IMG_LOCK();
  if (gone) s_slots[slot - 1] = Slot();
  s_error = gone ? "" : "Deleting the file failed";
  s_delete &= static_cast<uint16_t>(~(1U << slot));
  IMG_UNLOCK();
  s_changes.fetch_add(1, std::memory_order_release);
}

static void loadDone(TftImageState failed) {
  TftImagePtr img;
  if (failed == TFT_IMG_LOADING) img.reset(s_job.img);
  else                           delete s_job.img;
  s_job.img = nullptr;
  IMG_LOCK();
  Slot& s = s_slots[s_job.slot - 1];
  s.wanted = false;
  s.failed = failed;
  s.failed_at = msNow();
  if (img) {
    s.in_use = img;
    s.keep = img;
    s.keep_since = msNow();
  }
  IMG_UNLOCK();
  if (failed != TFT_IMG_LOADING) {
    log_e("[TFT] picture %u not loaded: %s", s_job.slot,
          failed == TFT_IMG_NO_MEMORY ? "not enough PSRAM" : "damaged file");
  }
  s_job.slot = 0;
}

static void startLoad(uint8_t slot) {
  TftImageInfo info;
  tftImageInfo(slot, info);
  s_job.slot = slot;
  s_job.load = true;
  s_job.off  = 0;
  s_job.size = info.bytes();
  s_job.crc  = 0;
  s_job.img  = nullptr;
  if (ramFor(s_job.size)) {
    s_job.img = new (std::nothrow) TftImage();
    if (s_job.img) {
      s_job.img->w = info.w;
      s_job.img->h = info.h;
      s_job.img->alpha = info.alpha;
      s_job.img->px = tftImageAlloc(s_job.size);
    }
  }
  if (!s_job.img || !s_job.img->px) loadDone(TFT_IMG_NO_MEMORY);
}

static void stepLoad() {
  char name[24];
  fileName(name, sizeof(name), s_job.slot);
  const size_t n = std::min(READ_STEP, s_job.size - s_job.off);
  uint8_t* dst = s_job.img->px + s_job.off;
  if (fsRead(name, sizeof(TftImageHeader) + s_job.off, dst, n) != n) {
    loadDone(TFT_IMG_DAMAGED);
    return;
  }
  s_job.crc = crcAdd(s_job.crc, dst, n);
  s_job.off += n;
  if (s_job.off < s_job.size) return;
  loadDone(s_job.crc == s_slots[s_job.slot - 1].crc ? TFT_IMG_LOADING : TFT_IMG_DAMAGED);
}

// With little PSRAM a picture stays only while it is shown
static void dropUnused() {
  static uint32_t last = 0;
  const uint32_t now = msNow();
  if (now - last < 1000) return;
  last = now;
  if (ramFree() >= RAM_ROOMY) return;
  IMG_LOCK();
  for (Slot& s : s_slots) {
    if (s.keep && now - s.keep_since >= KEEP_MS) s.keep.reset();
  }
  IMG_UNLOCK();
}

void tftImagesLoop() {
  dropUnused();
  if (s_job.slot) {
    if (s_job.load) stepLoad();
    else            stepSave();
    return;
  }
  uint8_t del = 0, load = 0;
  IMG_LOCK();
  const bool save = s_up_px != nullptr;
  for (uint8_t slot = TFT_IMAGES_MAX; slot; --slot) {
    if (s_delete & (1U << slot)) del = slot;
    if (s_slots[slot - 1].wanted) load = slot;
  }
  IMG_UNLOCK();
  if (del)       runDelete(del);
  else if (save) startSave();
  else if (load) startLoad(load);
}

// ---------------------------------------------------------------------------
// Any task
// ---------------------------------------------------------------------------
bool tftImageInfo(uint8_t slot, TftImageInfo& out) {
  if (!slotOk(slot)) return false;
  IMG_LOCK();
  out = s_slots[slot - 1].info;
  IMG_UNLOCK();
  return out.w != 0;
}

uint8_t tftImageFind(const char* name) {
  uint8_t slot = 0;
  if (!name || !name[0]) return 0;
  IMG_LOCK();
  for (uint8_t i = 0; i < TFT_IMAGES_MAX && !slot; ++i) {
    if (s_slots[i].info.w && strcmp(s_slots[i].info.name, name) == 0) slot = i + 1;
  }
  IMG_UNLOCK();
  return slot;
}

TftImageState tftImageGet(uint8_t slot, TftImagePtr& out) {
  out.reset();
  if (!slotOk(slot)) return TFT_IMG_MISSING;
  TftImageState st = TFT_IMG_MISSING;
  IMG_LOCK();
  Slot& s = s_slots[slot - 1];
  if (s.info.w) {
    out = s.in_use.lock();
    if (out) {
      st = TFT_IMG_READY;
    } else {
      st = s.failed;                                // LOADING when nothing failed
      if (st == TFT_IMG_LOADING ||
          msNow() - s.failed_at >= RETRY_MS) {
        s.wanted = true;
      }
    }
  }
  IMG_UNLOCK();
  return st;
}

uint32_t tftImageChangeCount() { return s_changes.load(std::memory_order_acquire); }

// ---------------------------------------------------------------------------
// Web task
// ---------------------------------------------------------------------------
void tftImagesStatus(TftImagesStatus& out) {
  const size_t largest = ramLargest(), free_b = ramFree();
  out.ram_free = std::min(largest, free_b > RAM_RESERVE ? free_b - RAM_RESERVE : 0);
  out.max_total = maxTotal();
  IMG_LOCK();
  out.used    = usedBytes();
  out.busy    = s_up_px || s_delete;
  out.error   = s_error;
  IMG_UNLOCK();
}

const char* tftImageCheck(const TftImageInfo& info) {
  if (!nameOk(info.name)) return "Name: 1-15 characters a-z, 0-9, _ and -";
  if (!sizeOk(info))      return "Picture is bigger than 480 x 320";
  const size_t size = info.bytes();
  IMG_LOCK();
  const uint8_t slot = slotFor(info.name);
  const size_t  old  = slot ? s_slots[slot - 1].info.bytes() : 0;   // 0 for an empty slot
  const size_t  used = usedBytes() - old;
  const bool    busy = s_up_px || s_delete;
  IMG_UNLOCK();
  if (busy)                              return "The gateway is still storing the last change - try again";
  if (!slot)                             return "All 8 picture slots are taken - delete one first";
  if (used + size > maxTotal())          return "Over the limit for all pictures together - delete one or use a smaller size";
  // free space in the file system: checked by loopTask, it takes a while
  if (!ramFor(size))                     return "Not enough free PSRAM for this picture - use a smaller size";
  return nullptr;
}

const char* tftImageSubmit(const TftImageInfo& info, uint8_t* px) {
  // checked before px was allocated; only the web task adds uploads
  IMG_LOCK();
  const bool ok = !s_up_px && !s_delete;
  if (ok) {
    s_up = info;
    s_up_px = px;
    s_error = "";
  }
  IMG_UNLOCK();
  return ok ? nullptr : "The gateway is still storing the last change - try again";
}

bool tftImageDelete(uint8_t slot) {
  if (!slotOk(slot)) return false;
  IMG_LOCK();
  const bool ok = s_slots[slot - 1].info.w && !s_up_px;
  if (ok) s_delete |= static_cast<uint16_t>(1U << slot);
  IMG_UNLOCK();
  return ok;
}

size_t tftImageReadPixels(uint8_t slot, size_t offset, uint8_t* dst, size_t len) {
  char name[24];
  fileName(name, sizeof(name), slot);
  return fsRead(name, sizeof(TftImageHeader) + offset, dst, len);
}

#endif  // USE_TFT_DISPLAY
