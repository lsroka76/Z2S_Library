#pragma once

// ============================================================================
// Z2S TFT - build switch, limits and the stored layout (tft_cfg_v1.z2s)
//
// The whole TFT module is compiled only when the build passes
// -DUSE_TFT_DISPLAY=1 (CI variant S3_Host_16MB_*). Every other build - C6
// standalone, S3 4 MB / 8 MB - sees empty translation units: zero flash,
// zero RAM, no LVGL / LovyanGFX needed.
// ============================================================================

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <type_traits>

#if defined(__has_include)
  #if __has_include(<sdkconfig.h>)
    #include <sdkconfig.h>
  #endif
#endif

#if defined(USE_TFT_DISPLAY) && !defined(TFT_HOST_SIM)
  #if !defined(CONFIG_IDF_TARGET_ESP32S3) || \
      !(defined(BOARD_HAS_PSRAM) || defined(CONFIG_SPIRAM))
    #error "USE_TFT_DISPLAY needs an ESP32-S3 build with PSRAM (PSRAM=opi or PSRAM=enabled)"
  #endif
#endif

// 1 = Drop 1 hardware bring-up screen (colours, touch cross, PWM, memory)
// 0 = gateway dashboard (default)
#ifndef TFT_BRINGUP_TEST_MODE
  #define TFT_BRINGUP_TEST_MODE 0
#endif

// ============================================================================
// Constants & Limits
// ============================================================================
static constexpr uint32_t TFT_CFG_MAGIC       = 0x54465431UL; // "TFT1"
static constexpr uint16_t TFT_CFG_VERSION     = 2;   // 2 = 12 pages
static constexpr uint8_t  TFT_MAX_PAGES       = 12;
static constexpr uint8_t  TFT_MAX_SLOTS       = 6;   // Max slots (3x2 grid)
static constexpr uint8_t  TFT_IMAGES_MAX      = 16;  // uploaded pictures (tft_images.h)
static constexpr uint8_t  TFT_REMOTE_MAX      = 4;   // other gateways (tft_remote.h)
static constexpr uint8_t  TFT_CH_NONE         = 0xFF;
static constexpr size_t   TFT_SLOT_LABEL_LEN  = 20;  // 19 UTF-8 bytes + '\0'
static constexpr size_t   TFT_PAGE_TITLE_LEN  = 16;  // 15 UTF-8 bytes + '\0'

static constexpr const char TFT_CFG_FILE[]     = "tft_cfg_v2.z2s";
static constexpr const char TFT_CFG_BAK_FILE[] = "tft_cfg_v2.bak";

// ============================================================================
// Enums (1 byte each)
// ============================================================================
enum TftTemplate : uint8_t {
  TFT_TPL_DISABLED  = 0, // Page hidden from navigation
  TFT_TPL_GRID_2X2  = 1, // 4 tiles: 228x110 px (slots 0..3)
  TFT_TPL_GRID_3X2  = 2, // 6 tiles: 149x110 px (slots 0..5)
  TFT_TPL_SPLIT_1_2 = 3, // 3 tiles: Slot 0 Hero 228x228, Slots 1..2 228x110
  TFT_TPL_LIST_4    = 4, // 4 rows:  464x51 px  (slots 0..3)
  TFT_TPL_LUA       = 5, // filled by the script (z2s.tft_page), slots unused
  TFT_TPL_PANEL_CTL    = 6, // Calculated GPM controller: slot 0, small tiles 1..2, settings
  TFT_TPL_PANEL_HVAC   = 7, // Thermostat: slot 0, tiles 1..3
  TFT_TPL_PANEL_LEVEL  = 8, // Dimmer, Local PWM, roller shutter: slot 0, tiles 1..3
  TFT_TPL_PANEL_GAUGES = 9, // 3 gauges: slots 0..2 (range in icon_id / param), tiles 3..5
  TFT_TPL_PANEL_BLINDS = 10, // Up to 6 roller shutters and all of them together: slots 0..5
  TFT_TPL_PANEL_LIGHT  = 11, // Colour, white and brightness of one light: slot 0
  TFT_TPL_PANEL_SCENES = 12, // 6 scene buttons: slots 0..5, param = scene number, 0 = none
  TFT_TPL_COUNT
};

enum TftTileKind : uint8_t {
  TFT_TILE_AUTO       = 0, // Infer widget style from Supla channel type
  TFT_TILE_SWITCH     = 1, // Relay / valve / virtual switch
  TFT_TILE_SENSOR     = 2, // Single or dual numeric readout (T/H, GPM, EM, etc.)
  TFT_TILE_THERMOSTAT = 3, // HVAC current temp + setpoint + state badge
  TFT_TILE_SLIDER     = 4, // Dimmer / roller shutter / RGB brightness
  TFT_TILE_BINARY     = 5, // Door / window / motion / flood / logic gate
  TFT_TILE_CLOCK      = 6, // Clock & date widget (ideal for SPLIT_1_2 slot 0)
  TFT_TILE_SYS_ACTION = 7, // Gateway action (Permit Join, Reboot)
  TFT_TILE_SCENE      = 8, // Starts a scene (tft_scenes.h), param = its number 1..18
  TFT_TILE_COUNT
};

enum TftTapAction : uint8_t {
  TFT_TAP_AUTO     = 0, // Switch->toggle, HVAC/Slider->modal, Sensor->none
  TFT_TAP_TOGGLE   = 1, // Direct ON/OFF or HVAC toggle
  TFT_TAP_MODAL    = 2, // Open shared control overlay
  TFT_TAP_READONLY = 3, // Ignore touch
  TFT_TAP_SYS_CMD  = 4, // Execute TftUiAction stored in slot.param
  TFT_TAP_COUNT
};

enum TftSubField : uint8_t {
  TFT_FLD_DEFAULT    = 0, // Primary value (Temp, Power W, Relay state)
  TFT_FLD_SECONDARY  = 1, // 2nd attr (Humidity on T+H, Setpoint on HVAC, Current A)
  TFT_FLD_TERTIARY   = 2, // 3rd attr (Voltage V on EM, Cool setpoint)
  TFT_FLD_QUATERNARY = 3, // 4th attr (Total Energy kWh on EM, Valve opening on HVAC)
  TFT_FLD_BATTERY    = 4, // Parent Z2S_Device battery %
  TFT_FLD_RSSI       = 5, // Parent Z2S_Device RSSI (dBm)
  TFT_FLD_NONE       = 15 // Secondary only: show nothing
};

constexpr uint8_t tftPackFields(uint8_t primary_fld, uint8_t secondary_fld) {
  return static_cast<uint8_t>(((secondary_fld & 0x0F) << 4) | (primary_fld & 0x0F));
}
constexpr uint8_t tftPrimaryField(uint8_t field_sel)   { return field_sel & 0x0F; }
constexpr uint8_t tftSecondaryField(uint8_t field_sel) { return (field_sel >> 4) & 0x0F; }

// Slot flags (bitmask)
static constexpr uint8_t TFT_SLOT_FLAG_SHOW_UNIT      = (1U << 0);
static constexpr uint8_t TFT_SLOT_FLAG_SHOW_SECONDARY = (1U << 1);
static constexpr uint8_t TFT_SLOT_FLAG_CONFIRM_TAP    = (1U << 2);
static constexpr uint8_t TFT_SLOT_FLAG_INVERT_ACTIVE  = (1U << 3);
static constexpr uint8_t TFT_SLOT_FLAG_HIDE_ICON      = (1U << 4);

// Global display flags (bitmask)
static constexpr uint8_t TFT_DISP_FLAG_24H_CLOCK      = (1U << 0);
static constexpr uint8_t TFT_DISP_FLAG_NIGHT_CLOCK    = (1U << 1);
static constexpr uint8_t TFT_DISP_FLAG_AUTO_HOME      = (1U << 2);
static constexpr uint8_t TFT_DISP_FLAG_WAKE_ON_ALERT  = (1U << 3);
static constexpr uint8_t TFT_DISP_FLAG_WAKE_TAP_PASS  = (1U << 4); // SLEEP tap also acts
static constexpr uint8_t TFT_DISP_FLAG_NO_ANIM        = (1U << 5); // set = off, so older layouts have them on
static constexpr uint8_t TFT_DISP_FLAG_INVERT         = (1U << 6); // for panels without IPS, which show a negative

// ============================================================================
// Binary Layout Structs (Naturally 4-Byte Aligned, Zero Hidden Padding)
// The web editor (tft_web.cpp, /tft) reads and writes this exact layout,
// little-endian. Change it only together with TFT_CFG_VERSION.
// ============================================================================

// Exactly 32 bytes per slot
struct TftSlotConfig {
  uint8_t primary_ch;                  // 0:  Supla_channel (0..254), 0xFF = empty
  uint8_t secondary_ch;                // 1:  2nd Supla_channel, 0xFF = same/none
  uint8_t tile_kind;                   // 2:  TftTileKind (0 = auto)
  uint8_t tap_action;                  // 3:  TftTapAction on short tap
  uint8_t hold_action;                 // 4:  TftTapAction on long press
  uint8_t icon_id;                     // 5:  Icon LUT index (0 = auto)
  uint8_t color_id;                    // 6:  Accent palette index (0 = auto)
  uint8_t field_sel;                   // 7:  low nibble = primary, high = secondary
  uint8_t flags;                       // 8:  TFT_SLOT_FLAG_* bitmask
  uint8_t param;                       // 9:  Kind-specific (HVAC step*10, sys cmd ID, scene number)
  uint8_t gateway;                     // 10: 0 = own channels, 1..4 = another gateway (tft_remote.h)
  uint8_t reserved;                    // 11
  char    label[TFT_SLOT_LABEL_LEN];   // 12..31: Empty = fallback to Z2S channel name
};

// Settings of TFT_TPL_PANEL_CTL, kept in slot 5, which that layout doesn't use.
// As a slot it is an empty one (channel 0xFF, label ""), so nothing that walks
// over the slots needs to know. All 0 = defaults.
struct TftPanelSettings {
  uint8_t slot[13];                    // 0..12: as tftSlotSetEmpty()
  uint8_t manual_q;                    // 13: MANUAL ends after n x 15 min, 0 = 2 h, 255 = never
  int16_t min10, max10;                // 14..17: setpoint knob, 0.1 degrees, equal = 5..35
  uint8_t step10;                      // 18: 0 = 0.5
  uint8_t reserved[13];                // 19..31
};
static constexpr uint8_t TFT_PANEL_SETTINGS_SLOT = 5;

// Ends of a gauge in one byte: sign, 2 bits for the unit, 5 bits for how many
constexpr float tftGaugeEnd(uint8_t code) {
  const int   n = code & 0x1F;
  const int   u = (code >> 5) & 3;
  const int   v = n * (u == 0 ? 1 : u == 1 ? 5 : u == 2 ? 50 : 500);
  return static_cast<float>((code & 0x80) ? -v : v);
}

constexpr bool tftIsPanel(uint8_t tpl) {
  return tpl >= TFT_TPL_PANEL_CTL && tpl <= TFT_TPL_PANEL_SCENES;
}

// Exactly 212 bytes per page
struct TftPageConfig {
  uint8_t       template_id;                 // 0:  TftTemplate (0 = disabled)
  uint8_t       icon_id;                     // 1
  uint8_t       flags;                       // 2
  uint8_t       reserved;                    // 3
  char          title[TFT_PAGE_TITLE_LEN];   // 4..19
  TftSlotConfig slots[TFT_MAX_SLOTS];        // 20..211 (6 * 32 = 192 B)
};

// Exactly 16 bytes for global display & power settings
struct TftDisplaySettings {
  uint16_t dim_timeout_s;     // 0..1:   Seconds until dim (0 = never)
  uint16_t sleep_timeout_s;   // 2..3:   Seconds until sleep/night clock (0 = never)
  uint8_t  active_brightness; // 4:      Active backlight % (10..100)
  uint8_t  idle_brightness;   // 5:      Dimmed backlight % (0..50)
  uint8_t  rotation;          // 6:      ST7796 rotation (1 or 3 = landscape)
  uint8_t  dim2_brightness;   // 7:      Dimmed backlight % between dim2_from and dim2_to (0..50)
  uint8_t  default_page;      // 8:      0 = Built-in Home, 1..12 = Custom Page 1..12
  uint8_t  flags;             // 9:      TFT_DISP_FLAG_* bitmask
  uint8_t  home_ch[2];        // 10..11: 2 headline Supla_channels pinned to Home & Night Clock
  uint8_t  night_brightness;  // 12:     Backlight % of the night clock / screensaver (0 = off)
  uint8_t  saver_image;       // 13:     1..16 = this picture instead of the night clock, 0 = none
  uint8_t  dim2_from;         // 14:     Local time in quarters of an hour (0..95)
  uint8_t  dim2_to;           // 15:     Same; equal to dim2_from = not used
};

// Exactly 2,568 bytes (stored with CRC + .bak by z2s_little_fs). Keep it out
// of internal RAM and off the stacks: every copy lives in PSRAM.
struct TftConfigFile {
  uint32_t           magic;                  // 0..3:   TFT_CFG_MAGIC
  uint16_t           version;                // 4..5:   TFT_CFG_VERSION
  uint16_t           reserved;               // 6..7
  TftDisplaySettings display;                // 8..23:  16 bytes
  TftPageConfig      pages[TFT_MAX_PAGES];   // 24..2567: 12 * 212 = 2544 bytes
};

static_assert(sizeof(TftSlotConfig) == 32,          "TftSlotConfig size mismatch");
static_assert(sizeof(TftPanelSettings) == sizeof(TftSlotConfig), "it takes the place of a slot");
static_assert(sizeof(TftPageConfig) == 212,         "TftPageConfig size mismatch");
static_assert(sizeof(TftDisplaySettings) == 16,     "TftDisplaySettings size mismatch");
static_assert(sizeof(TftConfigFile) == 2568,        "TftConfigFile size mismatch");
static_assert(std::is_trivially_copyable<TftConfigFile>::value, "Must be POD-copyable");

inline void tftSlotSetEmpty(TftSlotConfig& slot) {
  memset(&slot, 0, sizeof(slot));
  slot.primary_ch   = TFT_CH_NONE;
  slot.secondary_ch = TFT_CH_NONE;
  slot.field_sel    = tftPackFields(TFT_FLD_DEFAULT, TFT_FLD_SECONDARY);
  slot.flags        = TFT_SLOT_FLAG_SHOW_UNIT | TFT_SLOT_FLAG_SHOW_SECONDARY;
}

inline void tftDisplaySetDefaults(TftDisplaySettings& d) {
  memset(&d, 0, sizeof(d));
  d.dim_timeout_s     = 60;
  d.sleep_timeout_s   = 300;
  d.active_brightness = 85;
  d.idle_brightness   = 15;
  d.night_brightness  = 3;
  d.rotation          = 1; // Landscape
  d.dim2_brightness   = 5; // not used until the hours are set
  d.default_page      = 0; // Built-in Home
  d.flags             = TFT_DISP_FLAG_24H_CLOCK | TFT_DISP_FLAG_NIGHT_CLOCK |
                        TFT_DISP_FLAG_AUTO_HOME;
  d.home_ch[0]        = TFT_CH_NONE;
  d.home_ch[1]        = TFT_CH_NONE;
}

inline void tftConfigSetDefaults(TftConfigFile& cfg) {
  memset(&cfg, 0, sizeof(cfg));
  cfg.magic   = TFT_CFG_MAGIC;
  cfg.version = TFT_CFG_VERSION;
  tftDisplaySetDefaults(cfg.display);

  for (uint8_t p = 0; p < TFT_MAX_PAGES; ++p) {
    cfg.pages[p].template_id = TFT_TPL_DISABLED;
    for (uint8_t s = 0; s < TFT_MAX_SLOTS; ++s) {
      tftSlotSetEmpty(cfg.pages[p].slots[s]);
    }
  }
}

// Is <minute> of the day (0..1439) between two quarters of an hour? Goes over
// midnight when from > to; equal = never.
constexpr bool tftInQuarters(uint8_t from, uint8_t to, int minute) {
  return from < to ? (minute >= from * 15 && minute < to * 15)
       : from > to ? (minute >= from * 15 || minute < to * 15)
                   : false;
}

// Clamps every field into its valid range and terminates the strings, so a
// damaged file or a bad upload can never index outside a table. Returns
// false only when magic / version do not match (nothing was changed then).
bool tftConfigSanitize(TftConfigFile& cfg);

// Ends the string and drops a character cut by the size limit
void tftTerminateUtf8(char* s, size_t cap);

// Tiles of a template (0 for TFT_TPL_DISABLED, Lua pages and panels)
uint8_t tftTemplateSlotCount(uint8_t template_id);

#if defined(USE_TFT_DISPLAY)

// ----------------------------------------------------------------------------
// The live layout (PSRAM, behind a mutex: tasks only, no interrupts). Written
// by loopTask, read by the UI and web tasks: never touch it directly, copy it
// in / out with these. Without a loaded layout they return the defaults.
// ----------------------------------------------------------------------------
void tftConfigCopyOut(TftConfigFile& out);
void tftConfigCopyDisplayOut(TftDisplaySettings& out);
uint8_t tftConfigPageTemplate(uint8_t page_index);   // any task

// Uninitialized layout buffer in PSRAM, nullptr when PSRAM is short
TftConfigFile* tftConfigAlloc();
void tftConfigFree(TftConfigFile* cfg);

// Loads tft_cfg_v2.z2s (or .bak, or defaults) into the live layout. Returns
// false when PSRAM is short: the display must not be started then.
bool tftConfigLoad();

// The UI task's own copy, allocated by tftConfigLoad(). UI task only.
TftConfigFile* tftConfigUiCopy();

// Sanitizes, stores in LittleFS (CRC + .bak), makes it live and asks the UI
// to rebuild. Returns false if the data was rejected or the save failed.
bool tftConfigCommit(const TftConfigFile& cfg);

// Same for the rotation alone (1 or 3), the rest of the layout stays as stored
bool tftConfigSetRotation(uint8_t rotation);

#endif  // USE_TFT_DISPLAY
