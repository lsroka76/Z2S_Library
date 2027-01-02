#pragma once

// ============================================================================
// Z2S TFT - display driver and cross-core signalling (no LVGL / LovyanGFX
// types here, so any gateway file can include it)
// ============================================================================

#include <stdint.h>
#include <stddef.h>
#include "tft_config.h"

// ============================================================================
// UI -> Gateway Decoupled Command Struct (8 bytes, POD)
// Pushed by the UI task, executed on loopTask by tftGatewayLoop().
// ============================================================================
enum TftUiAction : uint8_t {
  TFT_ACT_NONE          = 0,
  TFT_ACT_TOGGLE        = 1,
  TFT_ACT_SET_VALUE     = 2, // Dimmer %, Roller Shutter %, RGB colour brightness %
  TFT_ACT_SET_HVAC_TEMP = 3, // value = temp * 100 (e.g., 2150 = 21.50 C)
  TFT_ACT_SET_HVAC_MODE = 4, // value = SUPLA_HVAC_MODE_OFF / _CMD_SWITCH_TO_MANUAL / _CMD_WEEKLY_SCHEDULE
  TFT_ACT_PERMIT_JOIN   = 5, // value = duration seconds (0 = close)
  TFT_ACT_REBOOT        = 6,
  TFT_ACT_OTA_CHECK     = 7, // online update: look for new versions on GitHub
  TFT_ACT_OTA_INSTALL   = 8, // online update: install everything newer (C6 first)
  TFT_ACT_CONFIG_MODE   = 9, // restart into the Supla config mode
  TFT_ACT_ROTATE        = 10, // value = new display rotation (1 or 3), stored in the layout
  TFT_ACT_CTL_AUTO      = 11, // Calculated GPM controller: drives its output
  TFT_ACT_CTL_MANUAL    = 12, // it lets go of it, value = minutes (0 = for good)
  TFT_ACT_CTL_SETPOINT  = 13, // value = temp * 100
  TFT_ACT_STOP          = 14, // roller shutter
  TFT_ACT_SET_COLOR     = 15, // light: value = 0xRRGGBB, brightness stays
  TFT_ACT_SET_WHITE     = 16, // light: value = brightness %, param = temperature 0 (warm)..100, -1 = none
  TFT_ACT_LUA_RUN       = 17, // script library, value = slot: only this one
  TFT_ACT_LUA_MERGE     = 18, // next to the running ones
  TFT_ACT_LUA_STOP      = 19, // one of several
  TFT_ACT_SCENE         = 20, // value = scene number 1..18 (tft_scenes.h)
  TFT_ACT_LUA_FORM      = 21, // settings of a script: read them, value = slot
  TFT_ACT_LUA_FORM_SAVE = 22, // store what the display handed over (tft_scripts.h)
  TFT_ACT_COUNT
};

struct TftUiCommand {
  uint8_t channel_id;  // Supla_channel (0..254), or 0xFF for system actions
  uint8_t action;      // TftUiAction
  int16_t param;       // Optional secondary parameter (SET_VALUE: 1 = colour part)
  int32_t value;       // Primary command payload
};

static_assert(sizeof(TftUiCommand) == 8, "TftUiCommand must stay 8 bytes");

#if defined(USE_TFT_DISPLAY)

// Logical landscape resolution (panel native is 320x480)
static constexpr uint16_t TFT_HOR_RES = 480;
static constexpr uint16_t TFT_VER_RES = 320;

// ----------------------------------------------------------------------------
// Called once from setup() (loopTask). Initialises the panel, LVGL and the
// static UI task pinned to core 1. Returns false (and leaves the gateway
// running without a display) when PSRAM is short or the panel fails.
// ----------------------------------------------------------------------------
bool tftDriverBegin(uint8_t rotation = 1, uint8_t active_brightness_pct = 85,
                    bool invert = false);
bool tftDriverIsRunning();

// UI task only
void tftDriverApplyBacklightPct(uint8_t pct);
void tftDriverSetRotation(uint8_t rotation);
void tftDriverSetInvert(bool invert);

// Any task -> UI task, lock-free
void tftMarkChannelDirty(uint8_t channel_id);
void tftRequestLayoutReload();
void tftSetBacklightPct(uint8_t pct);
void tftRequestWake();               // alert / pairing: wake the backlight
// Brightness set by a script: % or TFT_BL_SETTING = as in the display settings.
// Any task; the UI task follows within 50 ms.
static constexpr uint8_t TFT_BL_SETTING = 0xFF;
struct TftBrightness { uint8_t active, dimmed, clock; };
void          tftSetBrightness(const TftBrightness& b);
TftBrightness tftGetBrightness();
uint32_t tftLastTouchMs();           // lv_tick of the last touch, 0 = none yet

// UI task <-> loopTask static command queue (12 x 8 B)
bool tftPushCommand(const TftUiCommand& cmd);
bool tftPopCommand(TftUiCommand& out_cmd);

#else

// Zero-cost stubs for builds without the display
inline bool tftDriverBegin(uint8_t = 1, uint8_t = 85, bool = false) { return false; }
inline bool tftDriverIsRunning() { return false; }
inline void tftMarkChannelDirty(uint8_t) {}
inline void tftRequestLayoutReload() {}
inline void tftSetBacklightPct(uint8_t) {}
inline void tftRequestWake() {}
inline bool tftPushCommand(const TftUiCommand&) { return false; }
inline bool tftPopCommand(TftUiCommand&) { return false; }

#endif // USE_TFT_DISPLAY
