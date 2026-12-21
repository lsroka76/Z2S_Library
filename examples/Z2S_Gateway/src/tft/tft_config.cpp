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

static void terminateUtf8(char* s, size_t cap) {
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
  if (d.rotation != 1 && d.rotation != 3) d.rotation = 1;
  if (d.default_page > TFT_MAX_PAGES) d.default_page = 0;
  if (d.sleep_timeout_s != 0 && d.dim_timeout_s != 0 &&
      d.sleep_timeout_s < d.dim_timeout_s) {
    d.sleep_timeout_s = d.dim_timeout_s;
  }

  for (uint8_t p = 0; p < TFT_MAX_PAGES; ++p) {
    TftPageConfig& page = cfg.pages[p];
    if (page.template_id >= TFT_TPL_COUNT) page.template_id = TFT_TPL_DISABLED;
    terminateUtf8(page.title, sizeof(page.title));

    for (uint8_t s = 0; s < TFT_MAX_SLOTS; ++s) {
      TftSlotConfig& slot = page.slots[s];
      if (slot.tile_kind   >= TFT_TILE_COUNT) slot.tile_kind   = TFT_TILE_AUTO;
      if (slot.tap_action  >= TFT_TAP_COUNT)  slot.tap_action  = TFT_TAP_AUTO;
      if (slot.hold_action >= TFT_TAP_COUNT)  slot.hold_action = TFT_TAP_AUTO;
      terminateUtf8(slot.label, sizeof(slot.label));
    }
  }
  return true;
}

#include "tft_driver.h"

#if defined(TFT_HOST_SIM)
  #include <mutex>
  static std::mutex s_cfg_mtx;
  #define CFG_LOCK()   s_cfg_mtx.lock()
  #define CFG_UNLOCK() s_cfg_mtx.unlock()
#else
  #include <Arduino.h>
  #include <freertos/FreeRTOS.h>
  #include <z2s_little_fs.h>
  static portMUX_TYPE s_cfg_mux = portMUX_INITIALIZER_UNLOCKED;
  #define CFG_LOCK()   portENTER_CRITICAL(&s_cfg_mux)
  #define CFG_UNLOCK() portEXIT_CRITICAL(&s_cfg_mux)
#endif

// Single live copy (1,296 B in BSS). Short critical sections only: a
// memcpy of 1.3 KB takes a few microseconds.
static TftConfigFile s_live_cfg;

void tftConfigCopyOut(TftConfigFile& out) {
  CFG_LOCK();
  memcpy(&out, &s_live_cfg, sizeof(out));
  CFG_UNLOCK();
}

void tftConfigCopyDisplayOut(TftDisplaySettings& out) {
  CFG_LOCK();
  memcpy(&out, &s_live_cfg.display, sizeof(out));
  CFG_UNLOCK();
}

uint8_t tftConfigPageTemplate(uint8_t page_index) {
  // one byte: no lock needed
  return (page_index < TFT_MAX_PAGES) ? s_live_cfg.pages[page_index].template_id
                                      : static_cast<uint8_t>(TFT_TPL_DISABLED);
}

static void setLive(const TftConfigFile& cfg) {
  CFG_LOCK();
  memcpy(&s_live_cfg, &cfg, sizeof(cfg));
  CFG_UNLOCK();
}

#if defined(TFT_HOST_SIM)

void tftConfigLoad() {
  TftConfigFile cfg;
  tftConfigSetDefaults(cfg);
  setLive(cfg);
}

bool tftConfigCommit(const TftConfigFile& in) {
  TftConfigFile cfg = in;
  if (!tftConfigSanitize(cfg)) return false;
  setLive(cfg);
  tftRequestLayoutReload();
  return true;
}

#else

void tftConfigLoad() {
  // Kept off the loopTask stack (1.3 KB)
  static TftConfigFile cfg;

  Z2S_FsLoadResult res = Z2S_loadFileWithCRCEx(
      TFT_CFG_FILE, reinterpret_cast<uint8_t*>(&cfg), sizeof(cfg));

  if (res == Z2S_FsLoadResult::OK && tftConfigSanitize(cfg)) {
    log_i("TFT layout loaded (%s)", TFT_CFG_FILE);
    setLive(cfg);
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
      setLive(cfg);
      return;
    }
  }

  log_i("TFT layout: defaults (no stored layout)");
  tftConfigSetDefaults(cfg);
  setLive(cfg);
}

bool tftConfigCommit(const TftConfigFile& in) {
  static TftConfigFile cfg;  // not on the async_tcp stack
  memcpy(&cfg, &in, sizeof(cfg));

  if (!tftConfigSanitize(cfg)) {
    log_w("TFT layout rejected (magic/version)");
    return false;
  }

  if (!Z2S_saveFileWithCRCAndBackup(
          TFT_CFG_FILE, reinterpret_cast<const uint8_t*>(&cfg), sizeof(cfg),
          TFT_CFG_BAK_FILE)) {
    log_e("TFT layout save failed");
    return false;
  }

  setLive(cfg);
  tftRequestLayoutReload();
  log_i("TFT layout saved and reloaded");
  return true;
}

#endif  // TFT_HOST_SIM
#endif  // USE_TFT_DISPLAY
