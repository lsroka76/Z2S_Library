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
bool tftDriverBegin(uint8_t rotation = 1, uint8_t active_brightness_pct = 85);
bool tftDriverIsRunning();

// UI task only
void tftDriverApplyBacklightPct(uint8_t pct);
void tftDriverSetRotation(uint8_t rotation);

// Any task -> UI task, lock-free
void tftMarkChannelDirty(uint8_t channel_id);
void tftRequestLayoutReload();
void tftSetBacklightPct(uint8_t pct);
void tftRequestWake();               // alert / pairing: wake the backlight

// Touch diagnostics (UI task): chip registers read at start-up and counters
struct TftTouchInfo {
  bool     chip_ok      = false;  // FT6336U answered on I2C
  uint8_t  chip_id      = 0;      // reg 0xA3 (0x64 = FT6336U)
  uint8_t  firmware     = 0;      // reg 0xA6
  uint8_t  vendor_id    = 0;      // reg 0xA8
  uint8_t  g_mode       = 0;      // reg 0xA4 (0 = INT held low, 1 = pulse)
  uint8_t  threshold    = 0;      // reg 0x80
  uint8_t  rate_active  = 0;      // reg 0x88 (report rate, Hz)
  uint8_t  ctrl         = 0;      // reg 0x86 (0 = always active, 1 = auto monitor)
  bool     use_int      = false;  // TFT_TOUCH_USE_INT
  uint32_t presses      = 0;      // finger-down edges seen by the driver
  uint32_t passed       = 0;      // of those, handed to LVGL (not swallowed)
  uint32_t glitches     = 0;      // one-poll drop-outs during a press, bridged
  bool     down         = false;  // finger on the glass right now
  int16_t  last_x       = -1;
  int16_t  last_y       = -1;
};
void tftDriverTouchInfo(TftTouchInfo& out);

// UI task <-> loopTask static command queue (12 x 8 B)
bool tftPushCommand(const TftUiCommand& cmd);
bool tftPopCommand(TftUiCommand& out_cmd);

#else

// Zero-cost stubs for builds without the display
inline bool tftDriverBegin(uint8_t = 1, uint8_t = 85) { return false; }
inline bool tftDriverIsRunning() { return false; }
inline void tftMarkChannelDirty(uint8_t) {}
inline void tftRequestLayoutReload() {}
inline void tftSetBacklightPct(uint8_t) {}
inline void tftRequestWake() {}
inline bool tftPushCommand(const TftUiCommand&) { return false; }
inline bool tftPopCommand(TftUiCommand&) { return false; }

#endif // USE_TFT_DISPLAY
