// ============================================================================
// Z2S TFT - gateway bridge (ESP32-S3 + PSRAM builds with USE_TFT_DISPLAY)
//
// Reads run on the UI task (core 1) and copy plain values into snapshots.
// Writes (tftBridgeExecute) run on loopTask, the same task as
// SuplaDevice.iterate(), the Web GUI callbacks and Lua drainCommands(), and
// use the same element calls as the Lua bridge (z2s_lua_bindings.cpp).
//
// Locking rules (never nested, never held while calling into LVGL):
//   - Z2S_Cores / Supla elements: SuplaDevice TimerAccessMutex
//   - Z2S_Devices:                Z2S_DevicesLock with a short timeout
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY) && !defined(TFT_HOST_SIM)

#include <Arduino.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_ota_ops.h>
#include <atomic>
#include <cmath>
#include <cstring>
#include <ctime>
#include <new>

#include <ZigbeeGateway.h>
#include <SuplaDevice.h>
#include <supla/auto_lock.h>
#include <supla/control/hvac_base.h>
#include <supla/control/roller_shutter_interface.h>
#include <supla/network/netif_wifi.h>
#include <supla/network/wifi_scan_result.h>
#include <supla/sensor/electricity_meter.h>
#include <supla/sensor/general_purpose_channel_base.h>

#include <Z2S_common.h>
#include <z2s_littlefs_config.h>
#include <Z2S_control/Z2S_local_action_handlers.h>
#include <Z2S_control/Z2S_rgbcct_interface.h>

#include "../../z2s_devices_table.h"
#include "../../z2s_version_info.h"

#include "tft_z2s_bridge.h"

static constexpr time_t     TFT_MIN_VALID_TIME = 1704067200;  // 2024-01-01
static constexpr TickType_t TFT_DEV_LOCK_WAIT  = pdMS_TO_TICKS(20);

// Permit-join bookkeeping (written on loopTask, read on the UI task)
static volatile uint32_t s_open_deadline_ms = 0;          // 0 = closed
static volatile uint32_t s_open_mask_lo     = 0;          // devices present at open
static volatile uint32_t s_open_mask_hi     = 0;
static volatile bool     s_open_mask_valid  = false;

// ----------------------------------------------------------------------------
// helpers
// ----------------------------------------------------------------------------

static void copyName(char* dst, size_t dst_size, const char* src) {
  if (!dst || dst_size == 0) return;
  dst[0] = '\0';
  if (!src) return;
  size_t n = strnlen(src, dst_size - 1);
  // never cut a UTF-8 sequence in half
  while (n > 0 && (static_cast<uint8_t>(src[n]) & 0xC0) == 0x80) n--;
  memcpy(dst, src, n);
  dst[n] = '\0';
}

static inline void setV(TftChSnap& s, uint8_t i, double v) {
  if (std::isnan(v) || std::isinf(v)) return;
  s.v[i] = static_cast<float>(v);
  s.v_valid |= (1U << i);
}

static uint8_t styleFromFunction(uint32_t fnc) {
  switch (fnc) {
    case SUPLA_CHANNELFNC_LIGHTSWITCH:
    case SUPLA_CHANNELFNC_STAIRCASETIMER:
      return TFT_STYLE_LIGHT;
    case SUPLA_CHANNELFNC_POWERSWITCH:
      return TFT_STYLE_POWER;
    case SUPLA_CHANNELFNC_OPENINGSENSOR_GATEWAY:
    case SUPLA_CHANNELFNC_OPENINGSENSOR_GATE:
    case SUPLA_CHANNELFNC_OPENINGSENSOR_GARAGEDOOR:
    case SUPLA_CHANNELFNC_OPENINGSENSOR_DOOR:
    case SUPLA_CHANNELFNC_OPENINGSENSOR_ROLLERSHUTTER:
    case SUPLA_CHANNELFNC_OPENINGSENSOR_ROOFWINDOW:
    case SUPLA_CHANNELFNC_OPENINGSENSOR_WINDOW:
      return TFT_STYLE_OPENING;
    case SUPLA_CHANNELFNC_FLOOD_SENSOR:
      return TFT_STYLE_FLOOD;
    case SUPLA_CHANNELFNC_MOTION_SENSOR:
      return TFT_STYLE_MOTION;
    default:
      return TFT_STYLE_GENERIC;
  }
}

// ----------------------------------------------------------------------------
// channel snapshot (caller holds the TimerAccessMutex)
// ----------------------------------------------------------------------------

static bool readChannelLocked(uint8_t ch_num, TftChSnap& s) {
  s = TftChSnap();
  s.ch = ch_num;

  Supla::Element* el   = Z2S_Core::getSuplaElementByChannelNumber(ch_num);
  Z2S_Core*       core = Z2S_Core::getZ2SCoreByChannelNumber(ch_num);
  if (!el && !core) return false;

  if (core) {
    uint8_t bat = core->getZbDeviceLastBatteryLevelPercentage();
    s.battery   = (bat <= 100) ? bat : 0xFF;
    s.rssi      = core->getZbDeviceLastRSSI();
  }

  Supla::Channel* ch = el ? el->getChannel() : nullptr;

  // Logic gate: local element without a Supla channel
  if (!ch) {
    if (core && core->getZ2SLocalChannelType() == LOCAL_CHANNEL_TYPE_ACTION_HANDLER) {
      s.kind     = TFT_CK_LOGIC;
      s.online   = true;
      s.readonly = true;
      uint8_t res = core->getLastLogicResult();
      s.on = (res == 1);
      return true;
    }
    s.kind = TFT_CK_OTHER;
    return true;
  }

  s.online = ch->isStateOnline();
  s.style  = styleFromFunction(ch->getDefaultFunction());
  if (s.battery == 0xFF) {
    uint8_t b = ch->getBatteryLevel();
    if (b <= 100) s.battery = b;
  }

  const uint8_t local_type = core ? core->getZ2SLocalChannelType() : 0;

  switch (ch->getChannelType()) {
    case SUPLA_CHANNELTYPE_RELAY:
      if (ch->isRollerShutterRelayType()) {
        s.kind = TFT_CK_SHUTTER;
        auto* rs = static_cast<Supla::Control::RollerShutterInterface*>(el);
        int pos = rs->getCurrentPosition();
        if (pos >= 0 && pos <= 100) {
          setV(s, 0, pos);
          s.on = pos < 100;   // "on" = not fully closed
        }
      } else {
        s.kind = TFT_CK_RELAY;
        s.on   = ch->getValueBool();
      }
      break;

    case SUPLA_CHANNELTYPE_VALVE_OPENCLOSE:
      s.kind = TFT_CK_VALVE;
      s.on   = !ch->getValueBool();   // byte 0: 0 = open
      break;

    case SUPLA_CHANNELTYPE_BINARYSENSOR:
      s.kind     = TFT_CK_BINARY;
      s.readonly = true;
      s.on       = ch->getValueBool();
      break;

    case SUPLA_CHANNELTYPE_THERMOMETER: {
      s.kind     = TFT_CK_THERMOMETER;
      s.readonly = true;
      double t = ch->getValueDouble();
      if (t > -272.0) setV(s, 0, t);
    } break;

    case SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR: {
      s.kind     = TFT_CK_TEMP_HUMI;
      s.readonly = true;
      double t = ch->getValueDoubleFirst();
      double h = ch->getValueDoubleSecond();
      if (t > -272.0) setV(s, 0, t);
      if (h >= 0.0)   setV(s, 1, h);
    } break;

    case SUPLA_CHANNELTYPE_PRESSURESENSOR: {
      s.kind     = TFT_CK_PRESSURE;
      s.readonly = true;
      double p = ch->getValueDouble();
      if (p >= 0.0) setV(s, 0, p);
    } break;

    case SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT:
    case SUPLA_CHANNELTYPE_GENERAL_PURPOSE_METER: {
      s.kind     = TFT_CK_GPM;
      s.readonly = true;
      auto* gpm = static_cast<Supla::Sensor::GeneralPurposeChannelBase*>(el);
      setV(s, 0, gpm->getCalculatedValue());
      s.precision = gpm->getValuePrecision();
      char unit[SUPLA_GENERAL_PURPOSE_UNIT_SIZE] = {};
      gpm->getUnitBeforeValue(unit);
      copyName(s.unit_before, sizeof(s.unit_before), unit);
      memset(unit, 0, sizeof(unit));
      gpm->getUnitAfterValue(unit);
      copyName(s.unit_after, sizeof(s.unit_after), unit);
    } break;

    case SUPLA_CHANNELTYPE_DIMMER:
      s.kind = TFT_CK_DIMMER;
      if (local_type == LOCAL_CHANNEL_TYPE_GPIO_PWM) {
        setV(s, 0, static_cast<Supla::Control::LocalPWM*>(el)->getPWM());
      } else {
        setV(s, 0, ch->getValueBrightness());
      }
      s.on = s.v[0] > 0.0f;
      break;

    case SUPLA_CHANNELTYPE_RGBLEDCONTROLLER:
      s.kind = TFT_CK_RGB;
      setV(s, 0, ch->getValueColorBrightness());
      s.on = s.v[0] > 0.0f;
      break;

    case SUPLA_CHANNELTYPE_DIMMERANDRGBLED:
      s.kind = TFT_CK_DIMMER_RGB;
      setV(s, 0, ch->getValueBrightness());
      setV(s, 1, ch->getValueColorBrightness());
      s.on = (s.v[0] > 0.0f) || (s.v[1] > 0.0f);
      break;

    case SUPLA_CHANNELTYPE_HVAC: {
      s.kind = TFT_CK_HVAC;
      auto* hvac = static_cast<Supla::Control::HvacBase*>(el);
      int16_t room = hvac->getPrimaryTemp();
      if (room > -27300 && room != INT16_MIN) setV(s, 0, room * 0.01);
      int heat = hvac->getTemperatureSetpointHeat();
      int cool = hvac->getTemperatureSetpointCool();
      if (heat != INT16_MIN) setV(s, 1, heat * 0.01);
      if (cool != INT16_MIN) setV(s, 2, cool * 0.01);
      s.hvac_mode     = static_cast<uint8_t>(hvac->getMode());
      s.on            = s.hvac_mode != SUPLA_HVAC_MODE_OFF &&
                        s.hvac_mode != SUPLA_HVAC_MODE_NOT_SET;
      s.hvac_heating  = ch->isHvacFlagHeating();
      s.hvac_cooling  = ch->isHvacFlagCooling();
      s.hvac_schedule = ch->isHvacFlagWeeklySchedule();
      s.readonly      = hvac->isMasterThermostatSet();
      int16_t mn = hvac->getTemperatureRoomMin();
      int16_t mx = hvac->getTemperatureRoomMax();
      if (mn != INT16_MIN && mx != INT16_MIN && mx > mn) {
        s.hvac_min = mn;
        s.hvac_max = mx;
      }
    } break;

    case SUPLA_CHANNELTYPE_ELECTRICITY_METER: {
      s.kind     = TFT_CK_EM;
      s.readonly = true;
      auto* em = static_cast<Supla::Sensor::ElectricityMeter*>(el);
      int64_t p = static_cast<int64_t>(em->getPowerActive(0)) +
                  em->getPowerActive(1) + em->getPowerActive(2);
      setV(s, 0, static_cast<double>(p) * 0.00001);
      setV(s, 1, em->getCurrent(0) * 0.001);
      setV(s, 2, em->getVoltage(0) * 0.01);
      uint64_t e = em->getFwdActEnergy(0) + em->getFwdActEnergy(1) +
                   em->getFwdActEnergy(2);
      setV(s, 3, static_cast<double>(e) * 0.00001);
    } break;

    default:
      s.kind     = TFT_CK_OTHER;
      s.readonly = true;
      break;
  }
  return true;
}

// ----------------------------------------------------------------------------
// UI task: reads
// ----------------------------------------------------------------------------

bool tftBridgeReadChannel(uint8_t ch, TftChSnap& out) {
  if (ch == TFT_CH_NONE) {
    out = TftChSnap();
    return false;
  }
  Supla::AutoLock lock(SuplaDevice.getTimerAccessMutex());
  return readChannelLocked(ch, out);
}

bool tftBridgeChannelName(uint8_t ch, char* buf, size_t buf_size) {
  if (!buf || buf_size == 0) return false;
  buf[0] = '\0';
  if (ch == TFT_CH_NONE) return false;
  Supla::AutoLock lock(SuplaDevice.getTimerAccessMutex());
  const char* name = Z2S_Core::getZ2SChannelNameByChannelNumber(ch);
  copyName(buf, buf_size, name);
  return buf[0] != '\0';
}

static inline void maskSet(uint64_t& m, int16_t idx) {
  if (idx >= 0 && idx < 64) m |= (1ULL << idx);
}

extern bool _zigbee_ncp_disabled;   // Z2S_Gateway.ino

bool tftBridgeZigbeeDisabled() {
  return _zigbee_ncp_disabled;
}

// ----------------------------------------------------------------------------
// config mode
// ----------------------------------------------------------------------------
static bool              s_config_mode = false;   // set before the UI task starts
static std::atomic<bool> s_configured{false};

bool tftBridgeConfigMode() { return s_config_mode; }

static bool identityLocked() {
  auto* cfg = Z2S_LittleFsConfig::instance();
  return cfg && cfg->guardState() != Z2S_ConfigGuard::OK;
}

static void readConfigured() {
  auto* cfg = Supla::Storage::ConfigInstance();
  s_configured.store(cfg && cfg->isMinimalConfigReady(false), std::memory_order_relaxed);
}

// --- settings entered on the display ---------------------------------------
// The UI task leaves one request, loopTask runs it. Allocated in config mode only.
struct SetupShared {
  TftSetupSnap    snap;                    // under the mutex
  TftSetupRequest pending;                 // under the mutex
  uint16_t        pending_seq = 0;         // under the mutex, 0 = none
  uint16_t        last_seq    = 0;         // UI task
  TftSetupRequest req;                     // loopTask
};
static SetupShared* s_setup = nullptr;

static SemaphoreHandle_t setupMutex() {
  static StaticSemaphore_t buf;
  static SemaphoreHandle_t m = xSemaphoreCreateMutexStatic(&buf);
  return m;
}
#define SETUP_LOCK()   xSemaphoreTake(setupMutex(), portMAX_DELAY)
#define SETUP_UNLOCK() xSemaphoreGive(setupMutex())

// Connection test. The access point stays up, but it follows the router's
// channel, so a phone on it may have to join again.
constexpr uint32_t SETUP_TEST_MS  = 25000;
constexpr uint32_t SETUP_RETRY_MS = 1500;   // one failure may be bad luck: two tries
static bool                 s_test_on = false;            // loopTask
static uint32_t             s_test_start_ms = 0;
static uint32_t             s_test_fail_ms  = 0;
static bool                 s_test_failed   = false;      // once, at s_test_fail_ms
static bool                 s_test_retried  = false;
static std::atomic<bool>    s_test_events{false};         // Wi-Fi events count now
static std::atomic<bool>    s_test_joined{false};
static std::atomic<uint8_t> s_test_fails{0};
static std::atomic<uint8_t> s_test_reason{0};

static void setupWifiEvent(arduino_event_id_t event, arduino_event_info_t info) {
  if (!s_test_events.load(std::memory_order_acquire)) return;
  if (event == ARDUINO_EVENT_WIFI_STA_CONNECTED) {
    s_test_joined.store(true, std::memory_order_relaxed);
  } else if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
    const uint8_t reason = info.wifi_sta_disconnected.reason;
    if (reason == WIFI_REASON_ASSOC_LEAVE) return;        // our own disconnect
    s_test_joined.store(false, std::memory_order_relaxed);
    s_test_reason.store(reason, std::memory_order_relaxed);
    s_test_fails.fetch_add(1, std::memory_order_release);
  }
}

static uint8_t setupFailState(uint8_t reason) {
  switch (reason) {
    case WIFI_REASON_AUTH_EXPIRE:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
      return TFT_SETUP_WRONG_PASSWORD;
    case WIFI_REASON_NO_AP_FOUND:
      return TFT_SETUP_NOT_FOUND;
    default:
      return TFT_SETUP_NO_CONNECTION;
  }
}

static void setupReport(uint16_t seq, uint8_t state, uint8_t reason = 0, int8_t rssi = 0) {
  SETUP_LOCK();
  if (seq) s_setup->snap.seq = seq;        // 0 = still the same request
  s_setup->snap.state  = state;
  s_setup->snap.reason = reason;
  s_setup->snap.rssi   = rssi;
  SETUP_UNLOCK();
}

static void setupTestEnd() {
  if (!s_test_on) return;
  s_test_on = false;
  s_test_events.store(false, std::memory_order_release);
  WiFi.disconnect();
}

static void setupTestStart(uint16_t seq) {
  static bool registered = false;
  if (!registered) {
    registered = true;
    WiFi.onEvent(setupWifiEvent);
  }
  setupTestEnd();
  WiFi.setAutoReconnect(false);
  s_test_joined.store(false, std::memory_order_relaxed);
  s_test_reason.store(0, std::memory_order_relaxed);
  s_test_fails.store(0, std::memory_order_relaxed);
  s_test_events.store(true, std::memory_order_release);
  s_test_on       = true;
  s_test_failed   = false;
  s_test_retried  = false;
  s_test_start_ms = millis();
  setupReport(seq, TFT_SETUP_TESTING);
  log_i("[TFT] Wi-Fi test started");
  WiFi.begin(s_setup->req.ssid, s_setup->req.password);
}

static void setupReqWipe() {
  memset(static_cast<void*>(&s_setup->req), 0, sizeof(s_setup->req));
}

static void setupTestLoop() {
  if (!s_test_on) return;
  const uint32_t now = millis();

  if (s_test_joined.load(std::memory_order_relaxed) && WiFi.status() == WL_CONNECTED) {
    const int8_t rssi = static_cast<int8_t>(WiFi.RSSI());
    setupTestEnd();
    setupReqWipe();
    setupReport(0, TFT_SETUP_CONNECTED, 0, rssi);
    log_i("[TFT] Wi-Fi test: connected, %d dBm", rssi);
    return;
  }

  const uint8_t fails = s_test_fails.load(std::memory_order_acquire);
  if (fails == 1 && !s_test_failed) {
    s_test_failed  = true;
    s_test_fail_ms = now;
  }
  if (fails == 1 && !s_test_retried && now - s_test_fail_ms >= SETUP_RETRY_MS) {
    s_test_retried = true;
    WiFi.disconnect();
    WiFi.begin(s_setup->req.ssid, s_setup->req.password);
    return;
  }
  const bool timeout = now - s_test_start_ms >= SETUP_TEST_MS;
  if (fails < 2 && !timeout) return;

  const uint8_t reason = s_test_reason.load(std::memory_order_relaxed);
  const uint8_t state  = s_test_joined.load(std::memory_order_relaxed)
                           ? static_cast<uint8_t>(TFT_SETUP_NO_IP) : setupFailState(reason);
  setupTestEnd();
  setupReqWipe();
  setupReport(0, state, reason);
  log_w("[TFT] Wi-Fi test failed, reason %u", reason);
}

// The same setters as the configuration page
static bool setupSave(const TftSetupRequest& r) {
  auto* cfg = Supla::Storage::ConfigInstance();
  if (!cfg || identityLocked()) return false;
  bool ok = true;
  if (r.ssid[0])   ok = cfg->setWiFiSSID(r.ssid) && cfg->setWiFiPassword(r.password) && ok;
  if (r.server[0]) ok = cfg->setSuplaServer(r.server) && ok;
  if (r.email[0])  ok = cfg->setEmail(r.email) && ok;
  if (!ok || !cfg->commit()) return false;
  SuplaDevice.disableLocalActionsIfNeeded();
  return true;
}

static void setupReadSaved() {
  auto* cfg = Supla::Storage::ConfigInstance();
  if (!cfg) return;
  char ssid[MAX_SSID_SIZE] = {};
  char pass[MAX_WIFI_PASSWORD_SIZE] = {};
  char email[SUPLA_EMAIL_MAXSIZE] = {};
  char server[SUPLA_SERVER_NAME_MAXSIZE] = {};
  cfg->getWiFiSSID(ssid);
  const bool has_password = cfg->getWiFiPassword(pass) && pass[0];
  memset(pass, 0, sizeof(pass));
  cfg->getEmail(email);
  cfg->getSuplaServer(server);
  SETUP_LOCK();
  TftSetupSnap& s = s_setup->snap;
  s.has_password = has_password;
  strlcpy(s.ssid, ssid, sizeof(s.ssid));
  strlcpy(s.email, email, sizeof(s.email));
  strlcpy(s.server, server, sizeof(s.server));
  SETUP_UNLOCK();
}

static void setupReadScan() {
  const auto* cache = Supla::WifiScanResultCache::Instance();
  const bool scanning = WiFi.scanComplete() == WIFI_SCAN_RUNNING;
  SETUP_LOCK();
  TftSetupSnap& s = s_setup->snap;
  s.scanning = scanning;
  if (!scanning && cache) {
    s.scanned   = cache->hasScan();
    s.net_count = 0;
    Supla::WifiScanResult r;
    for (uint8_t i = 0; i < cache->getCount() && s.net_count < TFT_SETUP_NETS; ++i) {
      if (!cache->getResult(i, &r) || !r.ssid[0]) continue;      // hidden networks
      TftSetupNet& n = s.nets[s.net_count++];
      strlcpy(n.ssid, r.ssid, sizeof(n.ssid));
      n.rssi = r.rssi;
    }
  }
  SETUP_UNLOCK();
}

static void setupRun(uint16_t seq) {
  TftSetupRequest& r = s_setup->req;
  switch (r.action) {
    case TFT_SETUP_SCAN: {
      auto* net = Supla::Network::Instance();
      if (!s_test_on && net && net->isWifiConfigRequired()) {    // true = a Supla::Wifi
        static_cast<Supla::Wifi*>(net)->startConfigModeScan();
      }
      setupReport(seq, TFT_SETUP_IDLE);
    } break;

    case TFT_SETUP_TEST:
      setupTestStart(seq);
      return;                              // the retry needs the password

    case TFT_SETUP_CANCEL:
      setupTestEnd();
      setupReport(seq, TFT_SETUP_IDLE);
      break;

    case TFT_SETUP_SAVE: {
      setupTestEnd();
      const bool ok = setupSave(r);
      setupReport(seq, ok ? TFT_SETUP_SAVED : TFT_SETUP_NOT_SAVED);
      if (ok) {
        log_i("[TFT] settings entered on the display saved");
        SuplaDevice.scheduleSoftRestart(2000);
      } else {
        log_w("[TFT] settings entered on the display not saved");
      }
    } break;

    default: break;
  }
  setupReqWipe();
}

static void setupLoop() {
  setupTestLoop();

  // a scan and a connection attempt disturb each other: the test waits
  const bool scanning = WiFi.scanComplete() == WIFI_SCAN_RUNNING;
  uint16_t seq = 0;
  SETUP_LOCK();
  if (s_setup->pending_seq && !(scanning && s_setup->pending.action == TFT_SETUP_TEST)) {
    seq = s_setup->pending_seq;
    s_setup->pending_seq = 0;
    s_setup->req = s_setup->pending;
    memset(static_cast<void*>(&s_setup->pending), 0, sizeof(s_setup->pending));
  }
  SETUP_UNLOCK();
  if (seq) setupRun(seq);

  static uint32_t last_ms = 0;
  if (millis() - last_ms >= 300) {
    last_ms = millis();
    setupReadScan();
  }
}

void tftBridgeReadSetup(TftSetupSnap& s) {
  if (!s_setup) { s = TftSetupSnap(); return; }
  SETUP_LOCK();
  s = s_setup->snap;
  SETUP_UNLOCK();
}

uint16_t tftBridgeSetupRequest(const TftSetupRequest& req) {
  if (!s_setup) return 0;
  uint16_t seq = 0;
  SETUP_LOCK();
  // a cancel replaces a test that waits for the end of a scan
  if (!s_setup->pending_seq || req.action == TFT_SETUP_CANCEL) {
    if (++s_setup->last_seq == 0) s_setup->last_seq = 1;
    seq = s_setup->pending_seq = s_setup->last_seq;
    s_setup->pending = req;
  }
  SETUP_UNLOCK();
  return seq;
}

void tftBridgeSetConfigMode() {
  s_config_mode = true;
  readConfigured();
  void* mem = heap_caps_malloc(sizeof(SetupShared), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!mem) return;
  s_setup = new (mem) SetupShared();
  setupReadSaved();
}

// The settings may be saved on the web page without a restart
void tftBridgeConfigModeLoop() {
  static uint32_t last_ms = 0;
  if (!s_config_mode) return;
  if (s_setup) setupLoop();
  if (millis() - last_ms < 3000) return;
  last_ms = millis();
  if (!s_configured.load(std::memory_order_relaxed)) readConfigured();
  if (s_setup) setupReadSaved();
}

void tftBridgeReadCfgMode(TftCfgModeSnap& s) {
  s = TftCfgModeSnap();
  s.configured = s_configured.load(std::memory_order_relaxed);
  s.locked = identityLocked();
  if (!(WiFi.getMode() & WIFI_MODE_AP)) return;
  copyName(s.ssid, sizeof(s.ssid), WiFi.softAPSSID().c_str());
  const IPAddress ip = WiFi.softAPIP();
  snprintf(s.ip, sizeof(s.ip), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
  s.clients = WiFi.softAPgetStationNum();
  s.ap_up = s.ssid[0] && ip != IPAddress();
}

void tftBridgeReadSys(TftSysSnap& s, bool with_counts) {
  TftSysSnap prev_names;   // keep last_joined between calls without counts
  copyName(prev_names.last_joined, sizeof(prev_names.last_joined), s.last_joined);
  s = TftSysSnap();

  // --- network -------------------------------------------------------------
  s.wifi_up = (WiFi.status() == WL_CONNECTED);
  if (s.wifi_up) {
    s.wifi_rssi = static_cast<int8_t>(WiFi.RSSI());
    IPAddress ip = WiFi.localIP();
    snprintf(s.ip, sizeof(s.ip), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
  }
  s.supla_status = static_cast<int8_t>(SuplaDevice.getCurrentStatus());
  s.supla_ready  = (SuplaDevice.getCurrentStatus() == STATUS_REGISTERED_AND_READY);

  // --- Zigbee --------------------------------------------------------------
  s.zb_disabled = _zigbee_ncp_disabled;
  s.cfg_locked = identityLocked();
  s.zb_ready = !s.zb_disabled && Zigbee.started();
  const uint32_t deadline = s_open_deadline_ms;
  if (deadline) {
    int32_t left = static_cast<int32_t>(deadline - millis());
    if (left > 0) {
      s.zb_open      = true;
      s.zb_open_left = static_cast<uint16_t>((left + 999) / 1000);
    }
  }

  // --- memory / time / firmware -------------------------------------------
  s.uptime_s     = SuplaDevice.uptime.getUptime();
  s.sram_free    = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  s.sram_min     = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
  s.sram_largest = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
  s.psram_free   = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  time_t now = time(nullptr);
  s.now = (now >= TFT_MIN_VALID_TIME) ? now : 0;
  copyName(s.fw, sizeof(s.fw), Z2S_VERSION);
  copyName(s.last_joined, sizeof(s.last_joined), prev_names.last_joined);

  if (!with_counts) return;

  // --- devices (Z2S_DevicesLock) -------------------------------------------
  uint64_t present = 0;
  uint64_t online  = 0;
  int16_t  newest  = -1;
  char     newest_name[TFT_NAME_LEN] = {};
  {
    Z2S_DevicesLock lock(TFT_DEV_LOCK_WAIT);
    if (lock.isLocked()) {
      const uint64_t open_mask =
          (static_cast<uint64_t>(s_open_mask_hi) << 32) | s_open_mask_lo;
      for (Z2S_Device* d : Z2S_Devices) {
        if (!d) continue;
        int16_t idx = d->getDeviceIndex();
        if (idx < 0) continue;
        s.dev_total++;
        maskSet(present, idx);
        if (s_open_mask_valid && idx < 64 && !(open_mask & (1ULL << idx)) &&
            idx > newest) {
          newest = idx;
          copyName(newest_name, sizeof(newest_name), d->getDeviceLocalName());
        }
      }
    }
  }
  if (newest >= 0) {
    copyName(s.last_joined, sizeof(s.last_joined),
             newest_name[0] ? newest_name : "new device");
  }

  // --- channels (TimerAccessMutex): a device is online when any of its
  //     channels is online --------------------------------------------------
  {
    Supla::AutoLock lock(SuplaDevice.getTimerAccessMutex());
    for (Z2S_Core* c : Z2S_Cores) {
      if (!c) continue;
      Supla::Element* el = c->getZ2SElementPtr();
      if (!el) continue;
      s.channels++;
      uint8_t dev = c->getZbDeviceId();
      if (dev < 64 && (present & (1ULL << dev)) && el->getChannel() &&
          el->getChannel()->isStateOnline()) {
        online |= (1ULL << dev);
      }
    }
  }
  s.dev_online = static_cast<uint16_t>(__builtin_popcountll(online));
}

// ----------------------------------------------------------------------------
// online update (z2s_version_info.cpp)
// ----------------------------------------------------------------------------

static std::atomic<uint32_t> s_ota_cmd_seq{0};

bool tftBridgeOtaSupported() {
  // fixed at boot. With a single app slot (N8R2 build) the IDF returns the
  // running slot as the "next" one, so isHardwareCapableOfOta() alone passes.
  static int8_t cached = -1;
  if (cached < 0) {
    const esp_partition_t* next = esp_ota_get_next_update_partition(nullptr);
    cached = (next && next != esp_ota_get_running_partition() &&
              isHardwareCapableOfOta()) ? 1 : 0;
  }
  return cached == 1;
}

bool tftBridgeOtaBusy() {
  return Z2S_otaIsBusy();
}

namespace {
// polled 4x a second: keep the parser's small blocks out of internal RAM
struct PsramJsonAllocator : ArduinoJson::Allocator {
  void* allocate(size_t n) override { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM); }
  void  deallocate(void* p) override { heap_caps_free(p); }
  void* reallocate(void* p, size_t n) override {
    return heap_caps_realloc(p, n, MALLOC_CAP_SPIRAM);
  }
};
}  // namespace

void tftBridgeReadOta(TftOtaSnap& o) {
  static PsramJsonAllocator alloc;
  static char json[768];             // UI task only
  // before the status: once the number moves, the status is the command's
  const uint32_t seq = s_ota_cmd_seq.load(std::memory_order_acquire);

  Z2S_otaStatusJson(json, sizeof(json));
  JsonDocument doc(&alloc);
  if (deserializeJson(doc, json)) return;   // keep the last state

  o = TftOtaSnap();
  o.cmd_seq   = seq;
  o.busy      = doc["busy"].as<int>() != 0;
  o.checked   = doc["checked"].as<int>() != 0;
  o.check_ok  = doc["check_ok"].as<int>() != 0;
  o.gw_newer  = doc["gw"]["newer"].as<int>() != 0;
  o.ncp_newer = doc["ncp"]["newer"].as<int>() != 0;
  copyName(o.gw_cur, sizeof(o.gw_cur), doc["ver"]);
  copyName(o.gw_latest, sizeof(o.gw_latest), doc["gw"]["latest"]);
  copyName(o.ncp_cur, sizeof(o.ncp_cur), doc["ncp"]["cur"]);
  copyName(o.ncp_latest, sizeof(o.ncp_latest), doc["ncp"]["latest"]);
  copyName(o.check_err, sizeof(o.check_err), doc["check_err"]);

  JsonObjectConst job = doc["job"];
  const char* t = job["t"] | "";
  if (!t[0])                       o.job = TFT_OTA_JOB_NONE;
  else if (!strcmp(t, "check"))    o.job = TFT_OTA_JOB_CHECK;
  else if (!strcmp(t, "gateway"))  o.job = TFT_OTA_JOB_GATEWAY;
  else if (!strcmp(t, "ncp"))      o.job = TFT_OTA_JOB_NCP;
  else                             o.job = TFT_OTA_JOB_OTHER;
  const char* st = job["s"] | "";
  if (!strcmp(st, "running"))      o.state = TFT_OTA_RUNNING;
  else if (!strcmp(st, "success")) o.state = TFT_OTA_SUCCESS;
  else if (!strcmp(st, "failed"))  o.state = TFT_OTA_FAILED;
  o.cur   = job["cur"].as<uint32_t>();
  o.total = job["total"].as<uint32_t>();
  copyName(o.msg, sizeof(o.msg), job["msg"]);
}

uint16_t tftBridgeDeviceCount() {
  Z2S_DevicesLock lock(TFT_DEV_LOCK_WAIT);
  if (!lock.isLocked()) return 0;
  uint16_t n = 0;
  for (Z2S_Device* d : Z2S_Devices) {
    if (d && d->getDeviceIndex() >= 0) n++;
  }
  return n;
}

uint8_t tftBridgeListDevices(uint16_t first, TftDevSnap* out, uint8_t max) {
  if (!out || max == 0) return 0;
  uint8_t n = 0;
  {
    Z2S_DevicesLock lock(TFT_DEV_LOCK_WAIT);
    if (!lock.isLocked()) return 0;
    uint16_t pos = 0;
    for (Z2S_Device* d : Z2S_Devices) {
      if (!d || d->getDeviceIndex() < 0) continue;
      if (pos++ < first) continue;
      TftDevSnap& o = out[n];
      o = TftDevSnap();
      o.index   = static_cast<uint8_t>(d->getDeviceIndex());
      uint8_t b = d->getBatteryPercentage();
      o.battery = (b <= 100) ? b : 0xFF;
      o.rssi    = d->getRssi();
      copyName(o.name, sizeof(o.name), d->getDeviceLocalName());
      if (++n >= max) break;
    }
  }
  // channel count + online state, without the devices lock
  {
    Supla::AutoLock lock(SuplaDevice.getTimerAccessMutex());
    for (Z2S_Core* c : Z2S_Cores) {
      if (!c) continue;
      const uint8_t dev = c->getZbDeviceId();
      for (uint8_t i = 0; i < n; i++) {
        if (out[i].index != dev) continue;
        out[i].channels++;
        Supla::Element* el = c->getZ2SElementPtr();
        if (el && el->getChannel() && el->getChannel()->isStateOnline()) {
          out[i].online = true;
        }
      }
    }
  }
  return n;
}

static bool coreMatches(Z2S_Core* c, int16_t device_index) {
  if (!c || !c->getZ2SElementPtr()) return false;
  if (device_index < 0) return true;
  // local channels carry Zb_device_id 0xFF and never match a device
  return c->getZbDeviceId() == static_cast<uint8_t>(device_index);
}

uint16_t tftBridgeChannelCount(int16_t device_index) {
  Supla::AutoLock lock(SuplaDevice.getTimerAccessMutex());
  uint16_t n = 0;
  for (Z2S_Core* c : Z2S_Cores) {
    if (coreMatches(c, device_index)) n++;
  }
  return n;
}

uint8_t tftBridgeListChannels(int16_t device_index, uint16_t first,
                              uint8_t* out, uint8_t max) {
  if (!out || max == 0) return 0;
  Supla::AutoLock lock(SuplaDevice.getTimerAccessMutex());
  uint16_t pos = 0;
  uint8_t  n   = 0;
  for (Z2S_Core* c : Z2S_Cores) {
    if (!coreMatches(c, device_index)) continue;
    if (pos++ < first) continue;
    int ch = c->getZ2SElementPtr()->getChannelNumber();
    if (ch < 0 || ch >= TFT_CH_NONE) {
      // logic gates have no Supla channel: use the Z2S channel number
      ch = c->getZ2SChannel()->Supla_channel;
    }
    out[n] = static_cast<uint8_t>(ch);
    if (++n >= max) break;
  }
  return n;
}

// ----------------------------------------------------------------------------
// loopTask: writes
// ----------------------------------------------------------------------------

static void execToggle(uint8_t ch) {
  Supla::Element* el = Z2S_Core::getSuplaElementByChannelNumber(ch);
  Supla::ActionHandler* handler = getActionHandlerPtr(ch);
  if (!el || !handler) {
    log_w("[TFT] toggle ignored: ch %u has no action handler", ch);
    return;
  }
  Supla::Channel* sch = el->getChannel();
  if (sch && sch->getChannelType() == SUPLA_CHANNELTYPE_VALVE_OPENCLOSE) {
    const bool open = !sch->getValueBool();
    handler->handleAction(0, open ? Supla::CLOSE : Supla::OPEN);
    return;
  }
  if (sch && sch->getChannelType() == SUPLA_CHANNELTYPE_HVAC) {
    auto* hvac = static_cast<Supla::Control::HvacBase*>(el);
    if (hvac->isMasterThermostatSet()) return;
    if (hvac->getMode() == SUPLA_HVAC_MODE_OFF) {
      hvac->applyNewRuntimeSettings(SUPLA_HVAC_MODE_CMD_TURN_ON);
    } else {
      hvac->applyNewRuntimeSettings(SUPLA_HVAC_MODE_OFF);
    }
    return;
  }
  handler->handleAction(0, Supla::TOGGLE);
}

static void execSetValue(uint8_t ch, int32_t value, int16_t param) {
  uint8_t pct = static_cast<uint8_t>(value < 0 ? 0 : (value > 100 ? 100 : value));

  Supla::Element* el   = Z2S_Core::getSuplaElementByChannelNumber(ch);
  Z2S_Core*       core = Z2S_Core::getZ2SCoreByChannelNumber(ch);
  if (!el || !el->getChannel()) return;
  Supla::Channel* sch = el->getChannel();

  if (sch->getChannelType() == SUPLA_CHANNELTYPE_RELAY &&
      sch->isRollerShutterRelayType()) {
    static_cast<Supla::Control::RollerShutterInterface*>(el)->setTargetPosition(pct);
    return;
  }

  if (core && core->getZ2SLocalChannelType() == LOCAL_CHANNEL_TYPE_GPIO_PWM) {
    static_cast<Supla::Control::LocalPWM*>(el)->setBrightness(pct);
    return;
  }

  // Zigbee lights are Z2S_RGBCCTInterface (local channel type 0 only)
  if (!core || core->getZ2SLocalChannelType() != 0) return;
  auto* light = static_cast<Supla::Control::Z2S_RGBCCTInterface*>(el);

  switch (sch->getChannelType()) {
    case SUPLA_CHANNELTYPE_DIMMER:
      light->setDimmerBrightness(pct);
      break;
    case SUPLA_CHANNELTYPE_RGBLEDCONTROLLER:
      light->setColorBrightness(pct);
      break;
    case SUPLA_CHANNELTYPE_DIMMERANDRGBLED:
      if (param == 1) light->setColorBrightness(pct);
      else            light->setDimmerBrightness(pct);
      break;
    default:
      break;
  }
}

static void execHvacTemp(uint8_t ch, int32_t value) {
  Supla::Element* el = Z2S_Core::getSuplaElementByChannelNumber(ch);
  if (!el || !el->getChannel() ||
      el->getChannel()->getChannelType() != SUPLA_CHANNELTYPE_HVAC) return;
  auto* hvac = static_cast<Supla::Control::HvacBase*>(el);
  if (hvac->isMasterThermostatSet()) {
    log_w("[TFT] setpoint ignored: ch %u follows a master thermostat", ch);
    return;
  }
  const int16_t heat = static_cast<int16_t>(value);
  // Same path as the Supla app and z2s.set_setpoint()
  if (!hvac->applyNewRuntimeSettings(SUPLA_HVAC_MODE_NOT_SET, heat, INT16_MIN, 0)) {
    log_w("[TFT] setpoint %d rejected by ch %u", heat, ch);
  }
}

static void execHvacMode(uint8_t ch, int32_t mode) {
  Supla::Element* el = Z2S_Core::getSuplaElementByChannelNumber(ch);
  if (!el || !el->getChannel() ||
      el->getChannel()->getChannelType() != SUPLA_CHANNELTYPE_HVAC) return;
  auto* hvac = static_cast<Supla::Control::HvacBase*>(el);
  if (hvac->isMasterThermostatSet()) return;
  switch (mode) {
    case SUPLA_HVAC_MODE_OFF:
    case SUPLA_HVAC_MODE_CMD_TURN_ON:
    case SUPLA_HVAC_MODE_CMD_WEEKLY_SCHEDULE:
    case SUPLA_HVAC_MODE_CMD_SWITCH_TO_MANUAL:
      hvac->applyNewRuntimeSettings(mode);
      break;
    default:
      log_w("[TFT] HVAC mode %ld not allowed from the display", (long)mode);
      break;
  }
}

void tftBridgeExecute(const TftUiCommand& cmd) {
  switch (cmd.action) {
    case TFT_ACT_TOGGLE:        execToggle(cmd.channel_id); break;
    case TFT_ACT_SET_VALUE:     execSetValue(cmd.channel_id, cmd.value, cmd.param); break;
    case TFT_ACT_SET_HVAC_TEMP: execHvacTemp(cmd.channel_id, cmd.value); break;
    case TFT_ACT_SET_HVAC_MODE: execHvacMode(cmd.channel_id, cmd.value); break;

    case TFT_ACT_PERMIT_JOIN:
      if (!Zigbee.started()) {
        log_w("[TFT] permit join ignored: Zigbee not started");
        break;
      }
      // Z2S_onOpenNetwork() follows through the gateway callback
      Zigbee.openNetwork(cmd.value > 0 ? (cmd.value > 254 ? 254 : cmd.value) : 0);
      break;

    case TFT_ACT_REBOOT:
      log_i("[TFT] reboot requested from the display");
      SuplaDevice.softRestart();
      break;

    // The flag is what the sketch sets when Supla enters config mode. Setting it
    // here saves one step: the normal restart stops Zigbee and keeps the last
    // sensor values, and the next start goes to config mode.
    case TFT_ACT_CONFIG_MODE: {
      auto* cfg = Supla::Storage::ConfigInstance();
      if (identityLocked() || !cfg || !cfg->setUInt8(Z2S_FORCE_CONFIG_ON_START, 1)) {
        log_w("[TFT] config mode not entered: the config can't be saved");
        break;
      }
      cfg->commit();
      log_i("[TFT] config mode requested from the display");
      SuplaDevice.softRestart();
    } break;

    // the UI turns the picture when it reloads the stored layout
    case TFT_ACT_ROTATE:
      if (!tftConfigSetRotation(static_cast<uint8_t>(cmd.value))) {
        log_e("[TFT] storing the new rotation failed");
      }
      break;

    // loopTask, like the Update Center's GUI commands
    case TFT_ACT_OTA_CHECK:
      if (!tftBridgeOtaSupported() || !Z2S_otaStartCheck()) {
        log_w("[TFT] update check not started");
      }
      s_ota_cmd_seq.fetch_add(1, std::memory_order_release);
      break;

    case TFT_ACT_OTA_INSTALL: {
      char err[96] = "not supported on this board";
      log_i("[TFT] update requested from the display");
      if (!tftBridgeOtaSupported() ||
          !Z2S_otaStartInstall(Z2SOtaTarget::ALL, err, sizeof(err))) {
        log_w("[TFT] update not started: %s", err);
      }
      s_ota_cmd_seq.fetch_add(1, std::memory_order_release);
    } break;

    default:
      break;
  }
  if (cmd.channel_id != TFT_CH_NONE) tftMarkChannelDirty(cmd.channel_id);
}

void tftBridgeOnNetworkOpen(uint8_t permit_duration_s) {
  if (permit_duration_s == 0) {
    s_open_deadline_ms = 0;
    return;
  }
  uint64_t mask = 0;
  {
    Z2S_DevicesLock lock(pdMS_TO_TICKS(100));
    if (lock.isLocked()) {
      for (Z2S_Device* d : Z2S_Devices) {
        if (d) maskSet(mask, d->getDeviceIndex());
      }
    }
  }
  s_open_mask_lo     = static_cast<uint32_t>(mask);
  s_open_mask_hi     = static_cast<uint32_t>(mask >> 32);
  s_open_mask_valid  = true;
  uint32_t dl = millis() + permit_duration_s * 1000UL;
  s_open_deadline_ms = dl ? dl : 1;
}

#endif  // USE_TFT_DISPLAY && !TFT_HOST_SIM
