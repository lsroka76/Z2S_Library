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

#include "../../z2s_channel_control.h"
#include "../../z2s_devices_table.h"
#include "../../z2s_restart_info.h"
#include "../../z2s_version_info.h"

#include "tft_z2s_bridge.h"
#include "tft_scenes.h"
#include "tft_scripts.h"

static constexpr time_t     TFT_MIN_VALID_TIME = 1704067200;  // 2024-01-01
static constexpr TickType_t TFT_DEV_LOCK_WAIT  = pdMS_TO_TICKS(20);

// Permit-join bookkeeping (written on loopTask, read on the UI task)
static volatile uint32_t s_open_deadline_ms = 0;          // 0 = closed
static volatile uint32_t s_open_mask_lo     = 0;          // devices present at open
static volatile uint32_t s_open_mask_hi     = 0;
static volatile bool     s_open_mask_valid  = false;

// ----------------------------------------------------------------------------
// UI task: reads
// ----------------------------------------------------------------------------

bool tftBridgeReadChannel(uint8_t ch, TftChSnap& out) {
  return Z2S_readChannelSnap(ch, out);
}

bool tftBridgeChannelName(uint8_t ch, char* buf, size_t buf_size) {
  return Z2S_channelSnapName(ch, buf, buf_size);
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
  Z2S_copyUtf8(s.ssid, sizeof(s.ssid), WiFi.softAPSSID().c_str());
  const IPAddress ip = WiFi.softAPIP();
  snprintf(s.ip, sizeof(s.ip), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
  s.clients = WiFi.softAPgetStationNum();
  s.ap_up = s.ssid[0] && ip != IPAddress();
}

void tftBridgeReadSys(TftSysSnap& s, bool with_counts) {
  TftSysSnap prev_names;   // keep last_joined between calls without counts
  Z2S_copyUtf8(prev_names.last_joined, sizeof(prev_names.last_joined), s.last_joined);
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
  Z2S_copyUtf8(s.fw, sizeof(s.fw), Z2S_VERSION);
  Z2S_copyUtf8(s.last_joined, sizeof(s.last_joined), prev_names.last_joined);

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
          Z2S_copyUtf8(newest_name, sizeof(newest_name), d->getDeviceLocalName());
        }
      }
    }
  }
  if (newest >= 0) {
    Z2S_copyUtf8(s.last_joined, sizeof(s.last_joined),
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
  Z2S_copyUtf8(o.gw_cur, sizeof(o.gw_cur), doc["ver"]);
  Z2S_copyUtf8(o.gw_latest, sizeof(o.gw_latest), doc["gw"]["latest"]);
  Z2S_copyUtf8(o.ncp_cur, sizeof(o.ncp_cur), doc["ncp"]["cur"]);
  Z2S_copyUtf8(o.ncp_latest, sizeof(o.ncp_latest), doc["ncp"]["latest"]);
  Z2S_copyUtf8(o.check_err, sizeof(o.check_err), doc["check_err"]);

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
  Z2S_copyUtf8(o.msg, sizeof(o.msg), job["msg"]);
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
      Z2S_copyUtf8(o.name, sizeof(o.name), d->getDeviceLocalName());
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

uint16_t tftBridgeChannelCount(int16_t device_index) {
  return Z2S_channelCount(device_index);
}

uint8_t tftBridgeListChannels(int16_t device_index, uint16_t first,
                              uint8_t* out, uint8_t max) {
  return Z2S_listChannels(device_index, first, out, max);
}

// ----------------------------------------------------------------------------
// loopTask: writes
// ----------------------------------------------------------------------------

void tftBridgeExecute(const TftUiCommand& cmd) {
  switch (cmd.action) {
    case TFT_ACT_TOGGLE:        Z2S_channelToggle(cmd.channel_id); break;
    case TFT_ACT_SET_VALUE:     Z2S_channelSetValue(cmd.channel_id, cmd.value, cmd.param == 1); break;
    case TFT_ACT_SET_HVAC_TEMP: Z2S_channelSetHvacTemp(cmd.channel_id, cmd.value); break;
    case TFT_ACT_SET_HVAC_MODE: Z2S_channelSetHvacMode(cmd.channel_id, cmd.value); break;

    case TFT_ACT_STOP:          Z2S_channelStop(cmd.channel_id); break;
    case TFT_ACT_SET_COLOR:     Z2S_channelSetColour(cmd.channel_id, static_cast<uint32_t>(cmd.value)); break;
    case TFT_ACT_SET_WHITE:     Z2S_channelSetWhite(cmd.channel_id, cmd.value, cmd.param); break;
    case TFT_ACT_CTL_AUTO:      Z2S_controllerAuto(cmd.channel_id); break;
    case TFT_ACT_CTL_MANUAL:    Z2S_controllerManual(cmd.channel_id, static_cast<uint16_t>(cmd.value)); break;
    case TFT_ACT_CTL_SETPOINT:  Z2S_controllerSetpoint(cmd.channel_id, cmd.value); break;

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
      if (identityLocked() || !cfg || 
          !cfg->setUInt8(Z2S_FORCE_CONFIG_ON_START, Z2S_CONFIG_REASON_DISPLAY)) {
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

    case TFT_ACT_LUA_RUN:
    case TFT_ACT_LUA_MERGE:
    case TFT_ACT_LUA_STOP:
    case TFT_ACT_LUA_FORM:
    case TFT_ACT_LUA_FORM_SAVE:
      tftScriptsExecute(cmd.action, static_cast<uint8_t>(cmd.value));
      break;

    case TFT_ACT_SCENE:
      tftScenesStart(static_cast<uint8_t>(cmd.value));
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

// Nothing says whether a command arrived, but a Zigbee device answers it, and
// every message of a device counts as "seen". Battery thermostats sleep and
// take it later: no waiting for them.
uint8_t tftBridgeSceneSend(const TftSceneRow& r, const TftChSnap& now) {
  bool ok = false;
  switch (r.action) {
    case TFT_SC_OFF:
    case TFT_SC_ON:
      if (now.kind == TFT_CK_HVAC)
        ok = Z2S_channelSetHvacMode(r.ch, r.action == TFT_SC_ON ? SUPLA_HVAC_MODE_CMD_TURN_ON : SUPLA_HVAC_MODE_OFF);
      else {
        ok = Z2S_channelTurn(r.ch, r.action == TFT_SC_ON);
        // a light that is off already gets no command
        const bool light = now.kind != TFT_CK_RELAY && now.kind != TFT_CK_VALVE;
        if (ok && light && !now.on && r.action == TFT_SC_OFF) return TFT_SR_OK;
      }
      break;
    case TFT_SC_LEVEL:    ok = Z2S_channelSetValue(r.ch, r.level, false); break;
    case TFT_SC_WHITE:
      ok = r.level ? Z2S_channelSetWhite(r.ch, r.level, r.cct <= 100 ? r.cct : -1, true) : Z2S_channelTurn(r.ch, false);
      break;
    case TFT_SC_COLOR:
      ok = r.level ? Z2S_channelSetColour(r.ch, r.rgb, r.level) : Z2S_channelTurn(r.ch, false);
      break;
    case TFT_SC_TEMP:     ok = Z2S_channelSetHvacTemp(r.ch, r.temp); break;
    case TFT_SC_SCHEDULE: ok = Z2S_channelSetHvacMode(r.ch, SUPLA_HVAC_MODE_CMD_WEEKLY_SCHEDULE); break;
    default: break;
  }
  if (!ok) return TFT_SR_SKIPPED;
  if (now.kind == TFT_CK_HVAC) return TFT_SR_OK;
  Z2S_Core* core = Z2S_Core::getZ2SCoreByChannelNumber(r.ch);
  const bool zigbee = core && core->getZ2SLocalChannelType() == 0 && core->getZbDeviceModelId() != 0;
  return zigbee ? TFT_SR_WAIT : TFT_SR_OK;
}

bool tftBridgeSceneHeard(uint8_t ch, uint32_t sent_ms) {
  Z2S_Core* core = Z2S_Core::getZ2SCoreByChannelNumber(ch);
  const uint32_t seen = core ? core->getZbDeviceLastSeenMs() : 0;
  return seen && static_cast<int32_t>(seen - sent_ms) > 0;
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
