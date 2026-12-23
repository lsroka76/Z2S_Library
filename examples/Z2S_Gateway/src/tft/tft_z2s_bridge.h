#pragma once

// ============================================================================
// Z2S TFT - the only door between the UI and the gateway.
//
// The UI (tft_ui*.cpp, UI task on core 1) never includes Supla / Z2S headers.
// It reads plain snapshots through these functions and sends TftUiCommand
// messages that tftBridgeExecute() runs on loopTask - the same task that
// runs SuplaDevice.iterate(), the Web GUI callbacks and the Lua commands.
//
// Locking (tft_z2s_bridge.cpp):
//   - channel reads: SuplaDevice TimerAccessMutex (like z2s.get / Pushover)
//   - device list:   Z2S_DevicesLock with a timeout
//   - never both at once
// ============================================================================

#include <stdint.h>
#include <stddef.h>
#include <time.h>
#include "tft_config.h"
#include "tft_driver.h"

#if defined(USE_TFT_DISPLAY)

enum TftChKind : uint8_t {
  TFT_CK_NONE = 0,     // channel does not exist
  TFT_CK_RELAY,        // on/off relay, virtual relay, remote relay
  TFT_CK_VALVE,        // on = open
  TFT_CK_BINARY,       // on = active (raw Supla value)
  TFT_CK_THERMOMETER,  // v0 = °C
  TFT_CK_TEMP_HUMI,    // v0 = °C, v1 = %RH
  TFT_CK_PRESSURE,     // v0 = hPa
  TFT_CK_GPM,          // v0 = value, unit_before / unit_after / precision
  TFT_CK_DIMMER,       // v0 = brightness %
  TFT_CK_RGB,          // v0 = colour brightness %
  TFT_CK_DIMMER_RGB,   // v0 = white brightness %, v1 = colour brightness %
  TFT_CK_SHUTTER,      // v0 = closing % (0 = open, 100 = closed)
  TFT_CK_HVAC,         // v0 = room °C, v1 = heat setpoint, v2 = cool setpoint
  TFT_CK_EM,           // v0 = W (all phases), v1 = A, v2 = V (phase 1), v3 = kWh
  TFT_CK_LOGIC,        // logic gate (no Supla channel): on = last result
  TFT_CK_OTHER         // anything else: shown by name only
};

// Presentation hint from the Supla channel function
enum TftChStyle : uint8_t {
  TFT_STYLE_GENERIC = 0,
  TFT_STYLE_LIGHT,     // light switch relay
  TFT_STYLE_POWER,     // power switch relay
  TFT_STYLE_OPENING,   // door / window / gate / garage / roof window sensor (raw on = closed)
  TFT_STYLE_FLOOD,     // flood / leak sensor
  TFT_STYLE_MOTION     // motion / occupancy / presence
};

static constexpr size_t TFT_NAME_LEN = 40;   // channel / device names (UTF-8)
static constexpr size_t TFT_UNIT_LEN = 15;   // SUPLA_GENERAL_PURPOSE_UNIT_SIZE

struct TftChSnap {
  uint8_t ch          = TFT_CH_NONE;
  uint8_t kind        = TFT_CK_NONE;
  uint8_t style       = TFT_STYLE_GENERIC;
  bool    online      = false;
  bool    on          = false;     // relay ON, valve open, binary active, light lit, HVAC not off
  bool    readonly    = false;     // HVAC following a master thermostat, sensors
  uint8_t battery     = 0xFF;      // 0..100, 0xFF = unknown / mains
  int8_t  rssi        = 0;         // dBm, 0 = unknown
  uint8_t v_valid     = 0;         // bit i = v[i] holds a number
  float   v[4]        = {0, 0, 0, 0};
  // HVAC
  uint8_t hvac_mode   = 0;         // SUPLA_HVAC_MODE_*
  bool    hvac_heating  = false;
  bool    hvac_cooling  = false;
  bool    hvac_schedule = false;
  int16_t hvac_min    = 500;       // 0.01 °C
  int16_t hvac_max    = 3000;
  // General purpose measurement
  uint8_t precision   = 1;
  char    unit_before[TFT_UNIT_LEN + 1] = {};
  char    unit_after[TFT_UNIT_LEN + 1]  = {};

  bool has(uint8_t i) const { return (i < 4) && (v_valid & (1U << i)); }
};

struct TftDevSnap {
  uint8_t index     = 0xFF;        // Z2S device slot
  uint8_t channels  = 0;
  uint8_t battery   = 0xFF;
  int8_t  rssi      = 0;
  bool    online    = false;
  char    name[TFT_NAME_LEN] = {};
};

struct TftSysSnap {
  bool     wifi_up       = false;
  int8_t   wifi_rssi     = 0;
  char     ip[16]        = {};
  bool     supla_ready   = false;
  int8_t   supla_status  = 0;
  bool     zb_ready      = false;       // C6 NCP up and Zigbee started
  bool     zb_open       = false;       // permit join active
  bool     zb_disabled   = false;       // no-Zigbee mode (coprocessor mode "none")
  bool     cfg_locked    = false;       // Supla identity locked: config mode can't be entered
  uint16_t zb_open_left  = 0;           // seconds
  uint16_t dev_total     = 0;
  uint16_t dev_online    = 0;
  uint16_t channels      = 0;
  uint32_t uptime_s      = 0;
  uint32_t sram_free     = 0;
  uint32_t sram_min      = 0;
  uint32_t sram_largest  = 0;
  uint32_t psram_free    = 0;
  time_t   now           = 0;           // 0 = clock not set yet
  char     fw[32]        = {};
  char     last_joined[TFT_NAME_LEN] = {};  // newest device since the last permit join
};

// Online update, as the web Update Center sees it (Z2S_otaStatusJson())
enum TftOtaJob : uint8_t {
  TFT_OTA_JOB_NONE = 0, TFT_OTA_JOB_CHECK, TFT_OTA_JOB_GATEWAY, TFT_OTA_JOB_NCP,
  TFT_OTA_JOB_OTHER
};
enum TftOtaState : uint8_t { TFT_OTA_IDLE = 0, TFT_OTA_RUNNING, TFT_OTA_SUCCESS, TFT_OTA_FAILED };

struct TftOtaSnap {
  uint32_t cmd_seq   = 0;      // update commands from the display handled so far
  bool     busy      = false;
  bool     checked   = false;
  bool     check_ok  = false;
  bool     gw_newer  = false;
  bool     ncp_newer = false;
  uint8_t  job       = TFT_OTA_JOB_NONE;   // current / last job
  uint8_t  state     = TFT_OTA_IDLE;
  uint32_t cur       = 0;      // bytes
  uint32_t total     = 0;      // 0 = not known yet
  char     gw_cur[32]     = {};
  char     gw_latest[24]  = {};
  char     ncp_cur[32]    = {};
  char     ncp_latest[24] = {};
  char     check_err[80]  = {};
  char     msg[96]        = {};
};

// Config mode (the gateway restarted into it: access point up, no Zigbee, no Lua)
struct TftCfgModeSnap {
  bool    ap_up      = false;
  bool    configured = false;  // Wi-Fi and Supla are set: a restart leaves config mode
  bool    locked     = false;  // Supla identity locked: nothing can be saved
  uint8_t clients    = 0;      // phones / computers on the access point
  char    ssid[33]   = {};
  char    ip[16]     = {};
};

// Settings entered on the display in config mode. The Wi-Fi password only goes
// from the UI to the gateway, never back.
constexpr uint8_t TFT_SETUP_NETS = 8;

struct TftSetupNet {
  char   ssid[33] = {};
  int8_t rssi     = 0;
};

enum TftSetupState : uint8_t {
  TFT_SETUP_IDLE = 0,
  TFT_SETUP_TESTING,           // connecting to the entered network
  TFT_SETUP_CONNECTED,         // the test got an IP address
  TFT_SETUP_WRONG_PASSWORD,
  TFT_SETUP_NOT_FOUND,
  TFT_SETUP_NO_IP,             // joined, but no address from the router
  TFT_SETUP_NO_CONNECTION,     // any other reason, see TftSetupSnap::reason
  TFT_SETUP_SAVED,             // the gateway restarts
  TFT_SETUP_NOT_SAVED,
};

struct TftSetupSnap {
  char        ssid[33]    = {};  // saved settings
  char        email[256]  = {};
  char        server[65]  = {};
  bool        has_password = false;
  bool        scanning    = false;
  bool        scanned     = false;   // nets[] holds the result of a scan
  uint8_t     net_count   = 0;
  TftSetupNet nets[TFT_SETUP_NETS];
  uint16_t    seq         = 0;       // request that state / reason / rssi belong to
  uint8_t     state       = TFT_SETUP_IDLE;
  uint8_t     reason      = 0;       // wifi_err_reason_t of a failed test
  int8_t      rssi        = 0;       // of the tested network
};

enum TftSetupAction : uint8_t {
  TFT_SETUP_SCAN = 1,
  TFT_SETUP_TEST,              // ssid + password; nothing is saved
  TFT_SETUP_CANCEL,            // stop a running test
  TFT_SETUP_SAVE,              // the texts that are not empty, then restart
};

struct TftSetupRequest {
  uint8_t action       = 0;
  char    ssid[33]     = {};
  char    password[64] = {};
  char    email[256]   = {};
  char    server[65]   = {};
};

// ---------------------------------------------------------------------------
// UI task (reads)
// ---------------------------------------------------------------------------
bool     tftBridgeReadChannel(uint8_t ch, TftChSnap& out);
bool     tftBridgeChannelName(uint8_t ch, char* buf, size_t buf_size);
void     tftBridgeReadSys(TftSysSnap& out, bool with_counts);
// S3 host started with Zigbee coprocessor mode "none" (no C6, local channels only).
// Fixed at boot, before the UI starts.
bool     tftBridgeZigbeeDisabled();

// true = the gateway runs in config mode: the UI is the config mode screen only.
// Fixed before the UI starts.
bool     tftBridgeConfigMode();
void     tftBridgeReadCfgMode(TftCfgModeSnap& out);
void     tftBridgeReadSetup(TftSetupSnap& out);
// Returns the request's number (TftSetupSnap::seq), 0 = the last one still waits
uint16_t tftBridgeSetupRequest(const TftSetupRequest& req);

// false on boards that can't update themselves (one app slot, small flash)
bool     tftBridgeOtaSupported();
bool     tftBridgeOtaBusy();                 // cheap: a check or an update runs
void     tftBridgeReadOta(TftOtaSnap& out);

// Devices in table order. Returns how many were written to out[].
uint16_t tftBridgeDeviceCount();
uint8_t  tftBridgeListDevices(uint16_t first, TftDevSnap* out, uint8_t max);

// Channel numbers, all (device_index < 0) or one device's, in table order
uint16_t tftBridgeChannelCount(int16_t device_index);
uint8_t  tftBridgeListChannels(int16_t device_index, uint16_t first,
                               uint8_t* out, uint8_t max);

// ---------------------------------------------------------------------------
// loopTask (writes)
// ---------------------------------------------------------------------------
void     tftBridgeExecute(const TftUiCommand& cmd);
void     tftBridgeOnNetworkOpen(uint8_t permit_duration_s);
void     tftBridgeSetConfigMode();           // before tftDriverBegin()
void     tftBridgeConfigModeLoop();

#endif  // USE_TFT_DISPLAY
