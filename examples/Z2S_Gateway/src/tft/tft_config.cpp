#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

uint8_t tftTemplateSlotCount(uint8_t template_id) {
  switch (template_id) {
    case TFT_TPL_GRID_2X2:  return 4;
    case TFT_TPL_GRID_3X2:  return 6;
    case TFT_TPL_SPLIT_1_2: return 3;
    case TFT_TPL_LIST_4:    return 4;
    default:                return 0;
  }
}

void tftTerminateUtf8(char* s, size_t cap) {
  s[cap - 1] = '\0';
  size_t n = strlen(s);
  // drop a multi-byte sequence cut by the size limit
  size_t i = n;
  while (i > 0 && (static_cast<uint8_t>(s[i - 1]) & 0xC0) == 0x80) --i;
  if (i > 0 && (static_cast<uint8_t>(s[i - 1]) & 0x80)) {
    uint8_t lead = static_cast<uint8_t>(s[i - 1]);
    size_t need = (lead >= 0xF0) ? 4 : (lead >= 0xE0) ? 3 : (lead >= 0xC0) ? 2 : 1;
    if ((n - (i - 1)) < need) s[i - 1] = '\0';
  }
}

bool tftConfigSanitize(TftConfigFile& cfg) {
  if (cfg.magic != TFT_CFG_MAGIC || cfg.version != TFT_CFG_VERSION) {
    return false;
  }

  TftDisplaySettings& d = cfg.display;
  if (d.active_brightness < 10)  d.active_brightness = 10;
  if (d.active_brightness > 100) d.active_brightness = 100;
  if (d.idle_brightness > 50)    d.idle_brightness = 50;
  if (d.night_brightness > 30)   d.night_brightness = 30;
  if (d.dim2_brightness > 50)    d.dim2_brightness = 50;
  if (d.dim2_from > 95 || d.dim2_to > 95) d.dim2_from = d.dim2_to = 0;
  if (d.rotation != 1 && d.rotation != 3) d.rotation = 1;
  if (d.default_page > TFT_MAX_PAGES) d.default_page = 0;
  if (d.saver_image > TFT_IMAGES_MAX) d.saver_image = 0;
  if (d.sleep_timeout_s != 0 && d.dim_timeout_s != 0 &&
      d.sleep_timeout_s < d.dim_timeout_s) {
    d.sleep_timeout_s = d.dim_timeout_s;
  }

  for (uint8_t p = 0; p < TFT_MAX_PAGES; ++p) {
    TftPageConfig& page = cfg.pages[p];
    if (page.template_id >= TFT_TPL_COUNT) page.template_id = TFT_TPL_DISABLED;
    tftTerminateUtf8(page.title, sizeof(page.title));

    for (uint8_t s = 0; s < TFT_MAX_SLOTS; ++s) {
      TftSlotConfig& slot = page.slots[s];
      if (tftIsPanel(page.template_id)) slot.gateway = 0;   // own channels only
      if (slot.tile_kind   >= TFT_TILE_COUNT) slot.tile_kind   = TFT_TILE_AUTO;
      if (slot.tap_action  >= TFT_TAP_COUNT)  slot.tap_action  = TFT_TAP_AUTO;
      if (slot.hold_action >= TFT_TAP_COUNT)  slot.hold_action = TFT_TAP_AUTO;
      if (slot.gateway > TFT_REMOTE_MAX)      slot.gateway     = 0;
      tftTerminateUtf8(slot.label, sizeof(slot.label));
    }
  }
  return true;
}

#include "tft_driver.h"

#if defined(TFT_HOST_SIM)
  #include <stdlib.h>
  #include <mutex>
  static std::mutex s_cfg_mtx;
  #define CFG_LOCK()   s_cfg_mtx.lock()
  #define CFG_UNLOCK() s_cfg_mtx.unlock()
  #define CFG_ALLOC(n) malloc(n)
  #define CFG_FREE(p)  free(p)
#else
  #include <Arduino.h>
  #include <esp_heap_caps.h>
  #include <freertos/FreeRTOS.h>
  #include <freertos/semphr.h>
  #include <z2s_little_fs.h>

  // A mutex, not a spinlock: the layout is 2.5 KB of PSRAM, too long to copy
  // with interrupts off. Created on first use.
  static SemaphoreHandle_t cfgMutex() {
    static StaticSemaphore_t buf;
    static SemaphoreHandle_t m = xSemaphoreCreateMutexStatic(&buf);
    return m;
  }
  #define CFG_LOCK()   xSemaphoreTake(cfgMutex(), portMAX_DELAY)
  #define CFG_UNLOCK() xSemaphoreGive(cfgMutex())
  #define CFG_ALLOC(n) heap_caps_malloc((n), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
  #define CFG_FREE(p)  heap_caps_free(p)
#endif

// Both are allocated once by tftConfigLoad(), before the UI task and the web
// routes start, and kept.
static TftConfigFile* s_live_cfg = nullptr;
static TftConfigFile* s_ui_cfg   = nullptr;

TftConfigFile* tftConfigAlloc() {
  return static_cast<TftConfigFile*>(CFG_ALLOC(sizeof(TftConfigFile)));
}

void tftConfigFree(TftConfigFile* cfg) { CFG_FREE(cfg); }

TftConfigFile* tftConfigUiCopy() { return s_ui_cfg; }

void tftConfigCopyOut(TftConfigFile& out) {
  if (!s_live_cfg) { tftConfigSetDefaults(out); return; }
  CFG_LOCK();
  memcpy(&out, s_live_cfg, sizeof(out));
  CFG_UNLOCK();
}

void tftConfigCopyDisplayOut(TftDisplaySettings& out) {
  if (!s_live_cfg) { tftDisplaySetDefaults(out); return; }
  CFG_LOCK();
  memcpy(&out, &s_live_cfg->display, sizeof(out));
  CFG_UNLOCK();
}

uint8_t tftConfigPageTemplate(uint8_t page_index) {
  // one byte: no lock needed
  return (s_live_cfg && page_index < TFT_MAX_PAGES)
             ? s_live_cfg->pages[page_index].template_id
             : static_cast<uint8_t>(TFT_TPL_DISABLED);
}

static void setLive(const TftConfigFile& cfg) {
  CFG_LOCK();
  memcpy(s_live_cfg, &cfg, sizeof(cfg));
  CFG_UNLOCK();
}

static bool allocLive() {
  if (!s_live_cfg) s_live_cfg = tftConfigAlloc();
  if (!s_ui_cfg)   s_ui_cfg   = tftConfigAlloc();
  if (s_live_cfg && s_ui_cfg) return true;
  tftConfigFree(s_live_cfg);
  tftConfigFree(s_ui_cfg);
  s_live_cfg = s_ui_cfg = nullptr;
  return false;
}

// Reads the stored layout into cfg: the file, else the backup, else defaults
#if defined(TFT_HOST_SIM)

static void readStored(TftConfigFile& cfg) { tftConfigSetDefaults(cfg); }
static bool writeStored(const TftConfigFile&) { return true; }

#else

static void readStored(TftConfigFile& cfg) {
  Z2S_FsLoadResult res = Z2S_loadFileWithCRCEx(
      TFT_CFG_FILE, reinterpret_cast<uint8_t*>(&cfg), sizeof(cfg));

  if (res == Z2S_FsLoadResult::OK && tftConfigSanitize(cfg)) {
    log_i("TFT layout loaded (%s)", TFT_CFG_FILE);
    return;
  }

  if (res != Z2S_FsLoadResult::NOT_FOUND) {
    log_w("TFT layout %s unusable (%u) - trying backup", TFT_CFG_FILE,
          static_cast<unsigned>(res));
  }

  if (res != Z2S_FsLoadResult::MUTEX_TIMEOUT) {
    Z2S_FsLoadResult bak = Z2S_loadFileWithCRCEx(
        TFT_CFG_BAK_FILE, reinterpret_cast<uint8_t*>(&cfg), sizeof(cfg));
    if (bak == Z2S_FsLoadResult::OK && tftConfigSanitize(cfg)) {
      log_w("TFT layout recovered from %s", TFT_CFG_BAK_FILE);
      Z2S_saveFileWithCRC(TFT_CFG_FILE, reinterpret_cast<const uint8_t*>(&cfg),
                          sizeof(cfg));
      return;
    }
  }

  log_i("TFT layout: defaults (no stored layout)");
  tftConfigSetDefaults(cfg);
}

static bool writeStored(const TftConfigFile& cfg) {
  if (Z2S_saveFileWithCRCAndBackup(
          TFT_CFG_FILE, reinterpret_cast<const uint8_t*>(&cfg), sizeof(cfg),
          TFT_CFG_BAK_FILE)) {
    return true;
  }
  log_e("TFT layout save failed");
  return false;
}

#endif  // TFT_HOST_SIM

bool tftConfigLoad() {
  TftConfigFile* cfg = tftConfigAlloc();
  const bool ok = cfg && allocLive();
  if (ok) {
    readStored(*cfg);
    setLive(*cfg);
    memcpy(s_ui_cfg, cfg, sizeof(*cfg));
  }
  tftConfigFree(cfg);
  return ok;
}

bool tftConfigCommit(const TftConfigFile& in) {
  TftConfigFile* cfg = s_live_cfg ? tftConfigAlloc() : nullptr;
  if (!cfg) return false;
  memcpy(cfg, &in, sizeof(*cfg));

  const bool ok = tftConfigSanitize(*cfg) && writeStored(*cfg);
  if (ok) {
    setLive(*cfg);
    tftRequestLayoutReload();
  }
  tftConfigFree(cfg);
  return ok;
}

bool tftConfigSetRotation(uint8_t rotation) {
  TftConfigFile* cfg = s_live_cfg ? tftConfigAlloc() : nullptr;
  if (!cfg) return false;
  tftConfigCopyOut(*cfg);
  cfg->display.rotation = rotation;
  const bool ok = tftConfigCommit(*cfg);
  tftConfigFree(cfg);
  return ok;
}

#endif  // USE_TFT_DISPLAY
