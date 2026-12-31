#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <Z2S_log.h>

#include <atomic>

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <HTTPUpdate.h>
#include <esp_ota_ops.h>
#include <esp_heap_caps.h>
#include <esp_crt_bundle.h>

#include <SuplaDevice.h>
#include <supla/device/sw_update.h>

#include <Z2S_ssl_client.h>
#include "z2s_tls_verify.h"

#include <Z2S_Lua_Config.h>
#if Z2S_ENABLE_LUA
#include "z2s_lua_engine.h"
#include "z2s_task_end.h"
#endif

// GeminiProtocol.h defines USE_GEMINI_PROTOCOL_HOST on S3 - include it
// before any #if on that macro
#if CONFIG_IDF_TARGET_ESP32S3
#include "GeminiProtocol.h"
#endif

#include <Z2S_custom_actions_events.h>

#include "z2s_version_info.h"

/*****************************************************************************/

extern uint8_t _enable_cloud_ota;
extern bool _zigbee_ncp_disabled;  // S3 host running without the C6 NCP

void Z2S_rgbLedOverride(uint8_t r, uint8_t g, uint8_t b);
void Z2S_rgbLedRelease();

/*****************************************************************************/

static constexpr const char GITHUB_HOST[] = "github.com";
static constexpr const char GITHUB_LATEST_PATH[] =
  "/lsroka76/Z2S_Library/releases/latest";
static constexpr const char GITHUB_RELEASES_URL[] =
  "https://github.com/lsroka76/Z2S_Library/releases/";

// gateway image: same board and the same variant (logs / no_logs) as the
// running build; releases built in "fast_no_logs" mode have no logs image,
// so a missing logs image falls back to no_logs
#if CONFIG_IDF_TARGET_ESP32S3 && defined(ARDUINO_PARTITION_z2s_s3_16MB)
// S3 N16R8 TFT build (partitions/z2s_s3_16MB.csv) - its own release images
#define Z2S_GW_ASSET_PREFIX "Z2S_Gateway.S3_Host.16MB.OTA."
#elif CONFIG_IDF_TARGET_ESP32S3
#define Z2S_GW_ASSET_PREFIX "Z2S_Gateway.S3_Host.8MB.OTA."
#else
#define Z2S_GW_ASSET_PREFIX "Z2S_Gateway.8MB.OTA."
#endif

#if defined(CORE_DEBUG_LEVEL) && (CORE_DEBUG_LEVEL > 0)
#define Z2S_GW_ASSET_VARIANT "logs"
#else
#define Z2S_GW_ASSET_VARIANT "no_logs"
#endif

static constexpr const char GW_ASSET_PREFERRED[] =
  Z2S_GW_ASSET_PREFIX Z2S_GW_ASSET_VARIANT ".update_only.bin";
static constexpr const char GW_ASSET_FALLBACK[] =
  Z2S_GW_ASSET_PREFIX "no_logs.update_only.bin";

// C6 NCP images live in the rolling "ncp-latest" release (unified.yml,
// ncp_only mode) - never in the gateway's "latest" release
static constexpr const char NCP_RELEASE_TAG[] = "ncp-latest";
// For a C6 on its default link pins (USB D+/D-). A C6 built for other pins
// (it reports them in G_EVT_STACK_STARTED) gets ".txNN_rxMM." in the name -
// see ncpAssetName(). The C6 also refuses an image for other pins itself.
static constexpr const char NCP_ASSET[] =
  "Z2S_C6_NCP.4MB.no_logs.update_only.bin";
static constexpr const char MANIFEST_ASSET[] = "z2s_manifest.json";
static constexpr const char NCP_API_URL[] =
  "https://api.github.com/repos/lsroka76/Z2S_Library/releases/tags/"
  "ncp-latest";

static constexpr uint32_t OTA_WORKER_STACK = 8192;
static constexpr uint32_t OTA_STREAM_STALL_MS = 15000;
static constexpr uint32_t OTA_GW_START_TIMEOUT_MS = 15000;

/*****************************************************************************/

enum class OtaJob : uint8_t { NONE, CHECK, GATEWAY, NCP, NCP_RESET };
enum class OtaJobState : uint8_t { IDLE, RUNNING, SUCCESS, FAILED };

struct OtaShared {
  // last check
  bool     checked;
  bool     check_ok;
  char     gw_latest[24];
  bool     gw_newer;
  char     ncp_latest[24];
  bool     ncp_newer;
  char     check_err[80];
  // current / last job
  OtaJob      job;
  OtaJobState job_state;
  uint32_t    job_seq;      // bumped when a job finishes
  uint32_t    job_start_ms;
  size_t      cur;
  size_t      total;
  char        msg[96];
};

static OtaShared s_ota = {};
static portMUX_TYPE s_ota_mux = portMUX_INITIALIZER_UNLOCKED;

static TaskHandle_t s_worker = nullptr;
static std::atomic<bool> s_worker_busy{false};

// set by Z2S_otaStartInstall(), consumed by Z2sGitHubSwUpdate
static volatile uint32_t s_gui_gw_request_ms = 0;
// "update all": gateway follows a successful NCP update
static volatile bool s_chain_gateway = false;

/*****************************************************************************/

static void setJob(OtaJob job, OtaJobState state, const char *msg) {
  portENTER_CRITICAL(&s_ota_mux);
  s_ota.job = job;
  s_ota.job_state = state;
  s_ota.job_start_ms = millis();
  s_ota.cur = 0;
  s_ota.total = 0;
  strlcpy(s_ota.msg, msg ? msg : "", sizeof(s_ota.msg));
  portEXIT_CRITICAL(&s_ota_mux);
}

static void finishJob(OtaJobState state, const char *msg) {
  portENTER_CRITICAL(&s_ota_mux);
  s_ota.job_state = state;
  s_ota.job_seq++;
  strlcpy(s_ota.msg, msg ? msg : "", sizeof(s_ota.msg));
  portEXIT_CRITICAL(&s_ota_mux);
}

static void setProgress(size_t cur, size_t total) {
  portENTER_CRITICAL(&s_ota_mux);
  s_ota.cur = cur;
  s_ota.total = total;
  portEXIT_CRITICAL(&s_ota_mux);
}

static OtaShared snapshot() {
  OtaShared copy;
  portENTER_CRITICAL(&s_ota_mux);
  copy = s_ota;
  portEXIT_CRITICAL(&s_ota_mux);
  return copy;
}

/*****************************************************************************/

bool isVersionNewer(const char* current, const char* latest) {
  int currentMajor = 0, currentMinor = 0, currentPatch = 0;
  int latestMajor = 0, latestMinor = 0, latestPatch = 0;

  if (sscanf(current, "Z2S-%d.%d.%d", &currentMajor, &currentMinor,
             &currentPatch) != 3) {
    log_e("Failed to parse local version: %s", current);
    return false;
  }

  if (sscanf(latest, "v%d.%d.%d", &latestMajor, &latestMinor,
             &latestPatch) != 3) {
    log_e("Failed to parse GitHub version: %s", latest);
    return false;
  }

  if (latestMajor != currentMajor) return latestMajor > currentMajor;
  if (latestMinor != currentMinor) return latestMinor > currentMinor;
  return latestPatch > currentPatch;
}

#if defined(USE_GEMINI_PROTOCOL_HOST)
// installed "NCP-1.4.2-30/1 R1 U5" vs release "ncp-v1.4.3"
static bool isNcpVersionNewer(const char *installed, const char *latest) {
  int a = 0, b = 0, c = 0, x = 0, y = 0, z = 0;

  if (sscanf(installed, "NCP-%d.%d.%d", &a, &b, &c) != 3) return true;
  if (sscanf(latest, "ncp-v%d.%d.%d", &x, &y, &z) != 3) return false;

  if (x != a) return x > a;
  if (y != b) return y > b;
  return z > c;
}

#endif  // USE_GEMINI_PROTOCOL_HOST

/*****************************************************************************/

bool isHardwareCapableOfOta() {

  static int8_t cachedResult = -1;

  if (cachedResult >= 0) {
    return cachedResult == 1;
  }

  uint32_t flashSize = ESP.getFlashChipSize();

  if (flashSize < (8 * 1024 * 1024)) {

    log_e("OTA Error: Insufficient flash. Found %u MB, require 8 MB.",
          flashSize / (1024 * 1024));

    cachedResult = 0;
    return false;
  }

  const esp_partition_t* update_partition =
    esp_ota_get_next_update_partition(nullptr);

  // with a single app slot (S3 8 MB TFT build) the IDF returns the running
  // slot as the "next" one
  if (update_partition == nullptr ||
      update_partition == esp_ota_get_running_partition()) {

    log_e("OTA Error: No alternate OTA partition found.");

    cachedResult = 0;
    return false;
  }

  size_t currentSketchSize = ESP.getSketchSize();

  if (update_partition->size < currentSketchSize) {

    log_e("OTA Error: Update partition '%s' is too small (%u bytes).",
          update_partition->label, update_partition->size);

    cachedResult = 0;
    return false;
  }

  log_i("OTA Check Passed: Flash=%u MB, Target Partition='%s' (%u bytes)",
        flashSize / (1024 * 1024), update_partition->label,
        update_partition->size);

  cachedResult = 1;
  return true;
}

/*****************************************************************************/

bool Z2S_otaNcpSupported() {
#if defined(USE_GEMINI_PROTOCOL_HOST)
  return !_zigbee_ncp_disabled;
#else
  return false;
#endif
}

bool Z2S_otaIsBusy() {
  return s_worker_busy.load();
}

/*****************************************************************************/
// Network helpers - worker task only
/*****************************************************************************/

// Every connection to GitHub checks the server's certificate against the
// built-in roots (z2s_tls_roots.h). If GitHub moves to a CA that is not
// there, the online update stops working and says so; a firmware file can
// still be uploaded by hand.
//
// mbedTLS client for HTTPClient / httpUpdate. It doesn't use
// setCACertBundle():
// - that links the Arduino core's own list of 150 roots (69 KB), which doesn't
//   fit on a C6. Here only ESP-IDF's check is used, with our list.
// - stop() forgets the attached list, also between the two hosts of a
//   redirect, so the second connection would always fail.
extern "C" int esp_crt_verify_callback(
  void *buf, mbedtls_x509_crt *const crt, const int depth, uint32_t *const flags);

class GitHubClient : public WiFiClientSecure {
 public:
  GitHubClient() { setHandshakeTimeout(10); }

  int connect(const char *host, uint16_t port, int32_t timeout) override {
    _use_ca_bundle = true;
    sslclient->bundle_attach_cb = attachRoots;
    const int ok = WiFiClientSecure::connect(host, port, timeout);
    const int err = ok ? 0 : sslclient->last_error;
    // unknown CA (esp_crt_bundle) or wrong host name
    _refused = err == MBEDTLS_ERR_X509_FATAL_ERROR ||
               err == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED;
    return ok;
  }

  // The last connect() failed because of the certificate
  bool refused() const { return _refused; }

 private:
  static esp_err_t attachRoots(void *conf) {
    size_t len;
    const uint8_t *roots = Z2S_tlsRootBundle(len);
    const esp_err_t err = esp_crt_bundle_set(roots, len);
    if (err != ESP_OK) return -1;   // no connection without the check

    // the handshake wants some CA; the roots themselves are in the callback.
    // Only read, so const: 408 B of flash instead of RAM.
    static const mbedtls_x509_crt no_ca = {};
    auto *ssl_conf = static_cast<mbedtls_ssl_config *>(conf);
    mbedtls_ssl_conf_authmode(ssl_conf, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(ssl_conf, const_cast<mbedtls_x509_crt *>(&no_ca), nullptr);
    mbedtls_ssl_conf_verify(ssl_conf, esp_crt_verify_callback, nullptr);
    return ESP_OK;
  }

  bool _refused = false;
};

static constexpr const char CERT_REFUSED[] =
  "GitHub's certificate not trusted - upload the firmware file instead";

// GitHub answers /releases/latest with a 302 to /releases/tag/vX.Y.Z
//
// BearSSL (ESP_SSLClient, half duplex) instead of WiFiClientSecure: one
// receive/send buffer of 16 KB + 325 B, while mbedTLS takes two ~16.7 KB
// record buffers. On a C6 the Supla session already holds its two and the
// Lua arena splits the rest (device log 18 Dec: mbedTLS "Memory allocation
// failed" with Lua running). GitHub sends full 16 KB records, so the buffer
// can't be smaller.
static constexpr size_t GH_TLS_RX = 16384;
static constexpr size_t GH_TLS_NEED_BLOCK = GH_TLS_RX + 325 + 64;

static bool fetchLatestGatewayTag(
  char *tag, size_t tag_size, char *err, size_t err_size) {

  const size_t largest =
    heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
#if CONFIG_SPIRAM
  const bool have_psram = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM) >= GH_TLS_NEED_BLOCK;
#else
  const bool have_psram = false;
#endif
  if (!have_psram && largest < GH_TLS_NEED_BLOCK) {
    snprintf(err, err_size,
             "Not enough memory for the GitHub check (largest block %u B, need %u)",
             (unsigned)largest, (unsigned)GH_TLS_NEED_BLOCK);
    log_w("OTA check: %s", err);
    return false;
  }

  Z2S_TlsVerifier verifier;
  if (!verifier.begin(false)) {
    snprintf(err, err_size, "Can't check GitHub's certificate: %s", verifier.error());
    log_w("OTA check: %s", err);
    return false;
  }

  WiFiClient basic;
  ESP_SSLClient client;
  client.setCertStore(&verifier);
  client.setBufferSizes(GH_TLS_RX, 512);
  client.setDebugLevel(1);
  client.setClient(&basic);
  client.setTimeout(5000);

  if (!client.connect(GITHUB_HOST, 443)) {
    const size_t now_largest =
      heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (verifier.refused())
      snprintf(err, err_size, "GitHub: %s - upload the firmware file", verifier.error());
    else if (!have_psram && now_largest < GH_TLS_NEED_BLOCK)
      snprintf(err, err_size,
               "Not enough memory for the GitHub check (largest block %u B, need %u)",
               (unsigned)now_largest, (unsigned)GH_TLS_NEED_BLOCK);
    else
      snprintf(err, err_size, "GitHub connection failed");
    log_w("OTA check: %s", err);
    client.stop();
    return false;
  }

  client.printf(
    "GET %s HTTP/1.1\r\n"
    "Host: %s\r\n"
    "User-Agent: ZigBee2Supla-Gateway\r\n"
    "Connection: close\r\n\r\n",
    GITHUB_LATEST_PATH, GITHUB_HOST);
  client.flush();

  uint32_t start_ms = millis();
  while (client.connected() && !client.available() &&
         (millis() - start_ms < 5000)) {
    vTaskDelay(pdMS_TO_TICKS(10));
  }

  bool ok = false;

  if (client.find("/releases/tag/")) {

    char latest[24] = {};
    size_t len = client.readBytesUntil('\r', latest, sizeof(latest) - 1);
    latest[len] = '\0';

    for (size_t i = 0; i < len; ++i) {
      if (latest[i] == '"' || latest[i] == '\n' || latest[i] == ' ') {
        latest[i] = '\0';
        break;
      }
    }

    int x, y, z;
    if (sscanf(latest, "v%d.%d.%d", &x, &y, &z) == 3) {
      strlcpy(tag, latest, tag_size);
      ok = true;
    } else {
      snprintf(err, err_size, "Unexpected release tag '%s'", latest);
    }
  } else {
    snprintf(err, err_size, "GitHub latest release redirect not found");
  }

  client.stop();
  return ok;
}

/*****************************************************************************/

#if defined(USE_GEMINI_PROTOCOL_HOST)
// reads "ncp-vX.Y.Z" from the stream position on
static bool readNcpTag(Stream &stream, char *tag, size_t tag_size) {

  char digits[16] = {};
  size_t n = 0;
  uint32_t start_ms = millis();

  while (n < sizeof(digits) - 1 && (millis() - start_ms < 3000)) {
    int c = stream.read();
    if (c < 0) {
      vTaskDelay(pdMS_TO_TICKS(5));
      continue;
    }
    if ((c >= '0' && c <= '9') || c == '.') {
      digits[n++] = (char)c;
    } else {
      break;
    }
  }

  snprintf(tag, tag_size, "ncp-v%s", digits);

  int x, y, z;
  return sscanf(tag, "ncp-v%d.%d.%d", &x, &y, &z) == 3;
}

// version of the rolling ncp-latest release: z2s_manifest.json asset
// first, GitHub API (release name "... (ncp-vX.Y.Z)") as fallback
static bool fetchLatestNcpTag(
  char *tag, size_t tag_size, char *err, size_t err_size) {

  char url[160];
  bool ok = false;

  {
    GitHubClient client;

    HTTPClient http;
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setTimeout(8000);

    snprintf(url, sizeof(url), "%sdownload/%s/%s",
             GITHUB_RELEASES_URL, NCP_RELEASE_TAG, MANIFEST_ASSET);

    if (http.begin(client, url)) {
      if (http.GET() == HTTP_CODE_OK) {
        auto *stream = http.getStreamPtr();  // NetworkClient on core 3.x
        stream->setTimeout(3000);
        if (stream->find("ncp-v")) {
          ok = readNcpTag(*stream, tag, tag_size);
        }
      }
      http.end();
    }
  }

  if (ok) {
    return true;
  }

  log_i("NCP manifest not available - asking GitHub API");

  GitHubClient client;

  HTTPClient http;
  http.setTimeout(8000);
  http.setUserAgent("ZigBee2Supla-Gateway");

  if (!http.begin(client, NCP_API_URL)) {
    snprintf(err, err_size, "NCP: GitHub API connection failed");
    return false;
  }

  http.addHeader("Accept", "application/vnd.github+json");

  int code = http.GET();

  if (code == HTTP_CODE_OK) {
    auto *stream = http.getStreamPtr();  // NetworkClient on core 3.x
    stream->setTimeout(3000);
    // release name: "C6 NCP Latest (ncp-vX.Y.Z)"
    if (stream->find("ncp-v")) {
      ok = readNcpTag(*stream, tag, tag_size);
    }
    if (!ok) {
      snprintf(err, err_size, "NCP: version not found in ncp-latest");
    }
  } else {
    if (client.refused())
      snprintf(err, err_size, "NCP: GitHub's certificate not trusted");
    else
      snprintf(err, err_size, "NCP: GitHub API HTTP %d", code);
  }

  http.end();
  return ok;
}

#endif  // USE_GEMINI_PROTOCOL_HOST

/*****************************************************************************/
// Jobs - worker task only
/*****************************************************************************/

static void doCheck() {

  char gw_tag[24] = {};
  char err[80] = {};

  bool gw_ok = fetchLatestGatewayTag(gw_tag, sizeof(gw_tag), err, sizeof(err));
  bool gw_newer = gw_ok && isVersionNewer(Z2S_VERSION, gw_tag);

  char ncp_tag[24] = {};
  char ncp_err[64] = {};
  bool ncp_ok = false;
  bool ncp_newer = false;

#if defined(USE_GEMINI_PROTOCOL_HOST)
  // no NCP: skip the second GitHub request
  if (Z2S_otaNcpSupported())
    ncp_ok = fetchLatestNcpTag(
      ncp_tag, sizeof(ncp_tag), ncp_err, sizeof(ncp_err));

  if (ncp_ok) {
    // version unknown (C6 never reported - e.g. incompatible firmware):
    // offer the update so it can be repaired from here
    bool known = (GeminiBridge::getC6BootId() != 0);
    ncp_newer = !known ||
                isNcpVersionNewer(GeminiBridge::getNcpVersion(), ncp_tag);
  }
#endif

  char msg[96];

  if (!gw_ok) {
    snprintf(msg, sizeof(msg), "Check failed: %s", err);
  } else if (Z2S_otaNcpSupported() && !ncp_ok) {
    snprintf(msg, sizeof(msg), "Gateway checked; %s", ncp_err);
  } else if (gw_newer || ncp_newer) {
    snprintf(msg, sizeof(msg), "Update available");
  } else {
    snprintf(msg, sizeof(msg), "Everything is up to date");
  }

  portENTER_CRITICAL(&s_ota_mux);
  s_ota.checked = true;
  s_ota.check_ok = gw_ok;
  strlcpy(s_ota.gw_latest, gw_ok ? gw_tag : "", sizeof(s_ota.gw_latest));
  s_ota.gw_newer = gw_newer;
  strlcpy(s_ota.ncp_latest, ncp_ok ? ncp_tag : "", sizeof(s_ota.ncp_latest));
  s_ota.ncp_newer = ncp_newer;
  strlcpy(s_ota.check_err, gw_ok ? ncp_err : err, sizeof(s_ota.check_err));
  portEXIT_CRITICAL(&s_ota_mux);

  log_i("OTA check: gateway %s (newer %d), NCP %s (newer %d)",
        gw_ok ? gw_tag : "?", gw_newer, ncp_ok ? ncp_tag : "?", ncp_newer);

  finishJob(gw_ok ? OtaJobState::SUCCESS : OtaJobState::FAILED, msg);
}

/*****************************************************************************/

static void doGatewayInstall() {

  char tag[24];
  portENTER_CRITICAL(&s_ota_mux);
  strlcpy(tag, s_ota.gw_latest, sizeof(tag));
  portEXIT_CRITICAL(&s_ota_mux);

#if Z2S_ENABLE_LUA
  // C6: the download's TLS session needs the memory the Lua arena holds.
  // The gateway restarts after the update; on failure the script restarts.
  const bool lua_paused = Z2S_LuaEngine::instance().pauseForUpdate();
  if (lua_paused) log_i("Gateway OTA: Lua stopped, arena freed");
#endif

  GitHubClient client;

  httpUpdate.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  httpUpdate.rebootOnUpdate(false);
  httpUpdate.onProgress([](int cur, int total) {
    setProgress((size_t)cur, (size_t)total);
  });

  const char *assets[2] = { GW_ASSET_PREFERRED, GW_ASSET_FALLBACK };
  uint8_t asset_count = (strcmp(GW_ASSET_PREFERRED, GW_ASSET_FALLBACK) == 0)
                        ? 1 : 2;

  t_httpUpdate_return ret = HTTP_UPDATE_FAILED;
  char url[200];

  for (uint8_t i = 0; i < asset_count; i++) {

    // the exact release that was checked, "latest" if none
    if (tag[0])
      snprintf(url, sizeof(url), "%sdownload/%s/%s",
               GITHUB_RELEASES_URL, tag, assets[i]);
    else
      snprintf(url, sizeof(url), "%slatest/download/%s",
               GITHUB_RELEASES_URL, assets[i]);

    log_i("Gateway OTA from %s", url);
    setProgress(0, 0);

    ret = httpUpdate.update(client, url);

    if (ret == HTTP_UPDATE_FAILED &&
        httpUpdate.getLastError() == HTTP_UE_SERVER_FILE_NOT_FOUND &&
        (i + 1) < asset_count) {
      log_w("%s not in release - trying %s", assets[i], assets[i + 1]);
      continue;
    }
    break;
  }

  httpUpdate.onProgress(nullptr);

  char msg[96];

  switch (ret) {

    case HTTP_UPDATE_OK:
      log_i("Gateway OTA successful");
      finishJob(OtaJobState::SUCCESS, "Gateway updated - restarting...");
      // normally restarted by SuplaDevice when the SW update finishes
      if (SuplaDevice.getDeviceMode() != Supla::DEVICE_MODE_SW_UPDATE) {
        SuplaDevice.scheduleSoftRestart(1000);
      }
      break;

    case HTTP_UPDATE_NO_UPDATES:
      finishJob(OtaJobState::FAILED, "Server reported no update");
      break;

    default:
      if (client.refused())
        strlcpy(msg, CERT_REFUSED, sizeof(msg));
      else
        snprintf(msg, sizeof(msg), "Gateway update failed (%d): %s",
                 httpUpdate.getLastError(),
                 httpUpdate.getLastErrorString().c_str());
      log_e("%s", msg);
      finishJob(OtaJobState::FAILED, msg);
      break;
  }

#if Z2S_ENABLE_LUA
  if (ret != HTTP_UPDATE_OK && lua_paused)
    Z2S_LuaEngine::instance().resumeAfterUpdate();
#endif
}

/*****************************************************************************/

static void doNcpInstall() {

#if defined(USE_GEMINI_PROTOCOL_HOST)

  char asset[64];
  int ncp_tx = GeminiBridge::getNcpLinkPinTx();
  int ncp_rx = GeminiBridge::getNcpLinkPinRx();

  if ((ncp_tx == GEMINI_NCP_DEFAULT_PIN_TX) && (ncp_rx == GEMINI_NCP_DEFAULT_PIN_RX))
    snprintf(asset, sizeof(asset), "%s", NCP_ASSET);
  else
    snprintf(asset, sizeof(asset),
             "Z2S_C6_NCP.4MB.tx%d_rx%d.no_logs.update_only.bin", ncp_tx, ncp_rx);

  char url[200];
  snprintf(url, sizeof(url), "%sdownload/%s/%s",
           GITHUB_RELEASES_URL, NCP_RELEASE_TAG, asset);

  log_i("C6 NCP OTA from %s", url);

  GitHubClient client;

  HTTPClient http;
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setTimeout(10000);

  char msg[96] = "C6 NCP update failed";
  bool success = false;

  // download buffer: PSRAM while the update runs (the worker's 8 KB stack
  // also has to carry the TLS handshake)
  constexpr size_t BUF_SIZE = 1024;
  uint8_t *buf = static_cast<uint8_t *>(
    heap_caps_malloc(BUF_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!buf) buf = static_cast<uint8_t *>(malloc(BUF_SIZE));

  if (!buf) {
    finishJob(OtaJobState::FAILED, "C6 NCP: out of memory");
    return;
  }

  if (!http.begin(client, url)) {
    free(buf);
    finishJob(OtaJobState::FAILED, "C6 NCP: connection failed");
    return;
  }

  int code = http.GET();

  if (code != HTTP_CODE_OK) {
    if (client.refused())
      strlcpy(msg, CERT_REFUSED, sizeof(msg));
    else
      snprintf(msg, sizeof(msg), "C6 NCP: download HTTP %d", code);
  } else {

    int total = http.getSize();
    auto *stream = http.getStreamPtr();  // NetworkClient on core 3.x

    if (!GeminiBridge::hostNcpOtaBegin()) {
      snprintf(msg, sizeof(msg), "C6 NCP: OTA begin refused");
    } else {

      size_t written = 0;
      bool write_ok = true;
      uint32_t last_data_ms = millis();

      setProgress(0, total > 0 ? (size_t)total : 0);

      while (total < 0 || written < (size_t)total) {

        size_t avail = stream->available();

        if (avail == 0) {
          if (!http.connected()) break;
          if (millis() - last_data_ms > OTA_STREAM_STALL_MS) {
            snprintf(msg, sizeof(msg), "C6 NCP: download stalled at %u B",
                     (unsigned)written);
            write_ok = false;
            break;
          }
          vTaskDelay(pdMS_TO_TICKS(5));
          continue;
        }

        int n = stream->readBytes(
          buf, (avail > BUF_SIZE) ? BUF_SIZE : avail);

        if (n <= 0) continue;

        last_data_ms = millis();

        if (!GeminiBridge::hostNcpOtaWrite(buf, (size_t)n)) {
          snprintf(msg, sizeof(msg), "C6 NCP: write failed at %u B",
                   (unsigned)written);
          write_ok = false;
          break;
        }

        written += (size_t)n;
        setProgress(written, total > 0 ? (size_t)total : written);
      }

      if (write_ok && total > 0 && written < (size_t)total) {
        snprintf(msg, sizeof(msg), "C6 NCP: download incomplete (%u/%d B)",
                 (unsigned)written, total);
        write_ok = false;
      }

      if (write_ok) {
        if (GeminiBridge::hostNcpOtaEnd()) {
          success = true;
        } else if (GeminiBridge::getNcpOtaLastError() == GEMINI_OTA_ERR_LINK_PINS) {
          snprintf(msg, sizeof(msg),
                   "C6 NCP: image is for other C6 link pins - not installed");
        } else {
          snprintf(msg, sizeof(msg), "C6 NCP: image rejected by C6");
        }
      }

      // never leave an open Update session on the C6 - it would refuse
      // every following OTA begin until the C6 reboots
      if (!success) GeminiBridge::hostNcpOtaAbort();
    }
  }

  http.end();
  free(buf);

  if (success) {
    log_i("C6 NCP OTA successful");
    finishJob(OtaJobState::SUCCESS, "C6 NCP updated");
  } else {
    log_e("%s", msg);
    finishJob(OtaJobState::FAILED, msg);
  }

#else
  finishJob(OtaJobState::FAILED, "C6 NCP update not supported on this build");
#endif
}

/*****************************************************************************/

static void doNcpReset() {

#if defined(USE_GEMINI_PROTOCOL_HOST)

  // 1. close a stale OTA session first - with old NCP firmware that is the
  //    only recovery available without a power cycle
  bool rebooted = GeminiBridge::hostNcpOtaAbort();

  // 2. restart the C6 (EN pin if wired, else G_CMD_NCP_RESTART)
  if (rebooted || GeminiBridge::hostNcpRestart()) {
    log_i("C6 NCP restarted");
    finishJob(OtaJobState::SUCCESS, "C6 NCP restarted - gateway restarts too");
    return;
  }

  // old NCP firmware: no soft restart, but the OTA session was cleared
  finishJob(OtaJobState::FAILED,
            "C6 firmware can't soft-restart; OTA session cleared - retry NCP update");
#else
  finishJob(OtaJobState::FAILED, "C6 NCP reset not supported on this build");
#endif
}

/*****************************************************************************/

static void otaWorkerTask(void *param) {

  OtaJob job = (OtaJob)(uintptr_t)param;

  switch (job) {
    case OtaJob::CHECK:   doCheck(); break;
    case OtaJob::GATEWAY: doGatewayInstall(); break;
    case OtaJob::NCP:     doNcpInstall(); break;
    case OtaJob::NCP_RESET: doNcpReset(); break;
    default:              finishJob(OtaJobState::FAILED, "Unknown job"); break;
  }

  log_i("OTA worker: stack min %u",
        (unsigned)(uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t)));

  s_worker = nullptr;
  s_worker_busy.store(false);
  Z2S_endTask();
}

static bool startWorker(OtaJob job, const char *msg) {

  bool expected = false;
  if (!s_worker_busy.compare_exchange_strong(expected, true)) {
    return false;
  }

  setJob(job, OtaJobState::RUNNING, msg);

  if (xTaskCreate(otaWorkerTask, "Z2S_OTA", OTA_WORKER_STACK,
                  (void *)(uintptr_t)job, 1, &s_worker) != pdPASS) {
    s_worker = nullptr;
    finishJob(OtaJobState::FAILED, "Failed to start OTA task (out of RAM)");
    s_worker_busy.store(false);
    return false;
  }
  return true;
}

/*****************************************************************************/
// Public API - loop() context
/*****************************************************************************/

static void reportRefusal(const char *err);

bool Z2S_otaStartCheck() {
  return startWorker(OtaJob::CHECK, "Checking GitHub...");
}

/*****************************************************************************/

bool Z2S_otaStartNcpReset() {
  if (!Z2S_otaNcpSupported()) {
    reportRefusal("C6 NCP reset not supported on this build");
    return false;
  }
  if (!startWorker(OtaJob::NCP_RESET, "Restarting C6 NCP...")) {
    reportRefusal("Another update job is running");
    return false;
  }
  return true;
}

/*****************************************************************************/

// gateway images go through SuplaDevice's SW update mode (protocols are
// disconnected, Supla Cloud sees the progress, SuplaDevice restarts)
static bool requestGatewayUpdateViaSupla(char *err, size_t err_size) {

  if (SuplaDevice.getDeviceMode() != Supla::DEVICE_MODE_NORMAL) {
    snprintf(err, err_size, "Gateway is not in normal mode");
    return false;
  }

  setJob(OtaJob::GATEWAY, OtaJobState::RUNNING, "Starting gateway update...");
  uint32_t now_ms = millis();
  s_gui_gw_request_ms = now_ms ? now_ms : 1;  // 0 = no request
  SuplaDevice.handleAction(0, Supla::CHECK_SW_UPDATE);
  return true;
}

static bool startInstallImpl(
  Z2SOtaTarget target, char *err, size_t err_size);

// refusals are shown on the Update Center page like a failed job
static void reportRefusal(const char *err) {
  portENTER_CRITICAL(&s_ota_mux);
  s_ota.job = OtaJob::NONE;
  s_ota.job_state = OtaJobState::FAILED;
  s_ota.job_seq++;
  strlcpy(s_ota.msg, err, sizeof(s_ota.msg));
  portEXIT_CRITICAL(&s_ota_mux);
}

bool Z2S_otaStartInstall(Z2SOtaTarget target, char *err, size_t err_size) {

  char local_err[96];
  if (!err || err_size == 0) {
    err = local_err;
    err_size = sizeof(local_err);
  }
  err[0] = '\0';

  bool ok = startInstallImpl(target, err, err_size);

  if (!ok) {
    if (!err[0]) {
      snprintf(err, err_size, "Update could not be started");
    }
    log_w("OTA install refused: %s", err);
    // a busy worker keeps its own status
    if (!Z2S_otaIsBusy()) {
      reportRefusal(err);
    }
  }
  return ok;
}

static bool startInstallImpl(
  Z2SOtaTarget target, char *err, size_t err_size) {

  if (Z2S_otaIsBusy()) {
    snprintf(err, err_size, "Another update job is running");
    return false;
  }

  OtaShared st = snapshot();

  if (st.job == OtaJob::GATEWAY && st.job_state == OtaJobState::RUNNING) {
    snprintf(err, err_size, "Gateway update is already starting");
    return false;
  }

  if (!st.checked || !st.check_ok) {
    snprintf(err, err_size, "Check for updates first");
    return false;
  }

  bool ncp_ok = Z2S_otaNcpSupported() && st.ncp_latest[0] && st.ncp_newer;
  bool gw_ok = st.gw_newer && isHardwareCapableOfOta();

  switch (target) {

    case Z2SOtaTarget::GATEWAY:
      if (!isHardwareCapableOfOta()) {
        snprintf(err, err_size, "Hardware not capable of OTA");
        return false;
      }
      if (!st.gw_newer) {
        snprintf(err, err_size, "Gateway firmware is up to date");
        return false;
      }
      s_chain_gateway = false;
      return requestGatewayUpdateViaSupla(err, err_size);

    case Z2SOtaTarget::NCP:
      if (!ncp_ok) {
        snprintf(err, err_size, Z2S_otaNcpSupported()
                 ? "C6 NCP firmware is up to date"
                 : "C6 NCP update not supported on this build");
        return false;
      }
      s_chain_gateway = false;
      if (startWorker(OtaJob::NCP, "Updating C6 NCP...")) return true;
      snprintf(err, err_size, "Failed to start the C6 NCP update");
      return false;

    case Z2SOtaTarget::ALL:
      if (ncp_ok) {
        // C6 first: a new gateway may need the new NCP protocol
        s_chain_gateway = gw_ok;
        if (startWorker(OtaJob::NCP, "Updating C6 NCP...")) return true;
        s_chain_gateway = false;
        snprintf(err, err_size, "Failed to start the C6 NCP update");
        return false;
      }
      if (gw_ok) {
        s_chain_gateway = false;
        return requestGatewayUpdateViaSupla(err, err_size);
      }
      snprintf(err, err_size, "Everything is up to date");
      return false;

    default:
      snprintf(err, err_size, "Unknown update target");
      return false;
  }
}

/*****************************************************************************/

void Z2S_loopOta() {

  static bool led_override = false;
  static uint32_t handled_seq = 0;

  OtaShared st = snapshot();
  bool busy = Z2S_otaIsBusy();

  // status LED - magenta while an image is being written
  bool flashing = (st.job == OtaJob::GATEWAY || st.job == OtaJob::NCP) &&
                  st.job_state == OtaJobState::RUNNING;

  if (flashing && !led_override) {
    Z2S_rgbLedOverride(255, 0, 255);
    led_override = true;
  } else if (!flashing && led_override) {
    Z2S_rgbLedRelease();
    led_override = false;
  }

  // gateway update requested but SuplaDevice never started it
  if (st.job == OtaJob::GATEWAY && st.job_state == OtaJobState::RUNNING &&
      !busy && s_gui_gw_request_ms != 0 &&
      (millis() - st.job_start_ms > OTA_GW_START_TIMEOUT_MS)) {
    s_gui_gw_request_ms = 0;
    finishJob(OtaJobState::FAILED, "Gateway update did not start");
  }

  // finished NCP job: continue with the gateway or restart
  if (st.job_seq != handled_seq && !busy) {

    handled_seq = st.job_seq;

    if (st.job == OtaJob::NCP_RESET && st.job_state == OtaJobState::SUCCESS) {
      // same as after an NCP update: the host re-syncs with a fresh C6
      SuplaDevice.scheduleSoftRestart(3000);
    } else if (st.job == OtaJob::NCP && st.job_state == OtaJobState::SUCCESS) {

      if (s_chain_gateway) {
        s_chain_gateway = false;
        char err[64];
        if (!requestGatewayUpdateViaSupla(err, sizeof(err))) {
          finishJob(OtaJobState::FAILED, err);
          SuplaDevice.scheduleSoftRestart(3000);
        }
      } else {
        // the C6 rebooted into the new firmware - restart the host too
        SuplaDevice.scheduleSoftRestart(3000);
      }
    } else if (st.job == OtaJob::NCP) {
      s_chain_gateway = false;
    }
  }
}

/*****************************************************************************/
// Status JSON - any context
/*****************************************************************************/

static size_t jsonEscape(char *dst, size_t dst_size, const char *src) {

  size_t n = 0;
  for (; src && *src && n + 2 < dst_size; src++) {
    char c = *src;
    if (c == '"' || c == '\\') {
      dst[n++] = '\\';
      dst[n++] = c;
    } else if ((uint8_t)c < 0x20) {
      dst[n++] = ' ';
    } else {
      dst[n++] = c;
    }
  }
  dst[n] = '\0';
  return n;
}

static const char *jobName(OtaJob job) {
  switch (job) {
    case OtaJob::CHECK:   return "check";
    case OtaJob::GATEWAY: return "gateway";
    case OtaJob::NCP:     return "ncp";
    case OtaJob::NCP_RESET: return "ncp_reset";
    default:              return "";
  }
}

static const char *jobStateName(OtaJobState state) {
  switch (state) {
    case OtaJobState::RUNNING: return "running";
    case OtaJobState::SUCCESS: return "success";
    case OtaJobState::FAILED:  return "failed";
    default:                   return "idle";
  }
}

size_t Z2S_otaStatusJson(char *buf, size_t buf_size) {

  OtaShared st = snapshot();

  char ncp_cur[32] = "";
  bool ncp_known = false;

#if defined(USE_GEMINI_PROTOCOL_HOST)
  ncp_known = (GeminiBridge::getC6BootId() != 0);
  if (ncp_known) {
    jsonEscape(ncp_cur, sizeof(ncp_cur), GeminiBridge::getNcpVersion());
  }
#endif

  char msg[128];
  jsonEscape(msg, sizeof(msg), st.msg);
  char check_err[112];
  jsonEscape(check_err, sizeof(check_err), st.check_err);

  int n = snprintf(
    buf, buf_size,
    "{\"ver\":\"%s\",\"variant\":\"%s\",\"hw\":%d,\"ncp_sup\":%d,"
    "\"zb\":%d,"
    "\"cloud\":%d,\"busy\":%d,\"checked\":%d,\"check_ok\":%d,"
    "\"check_err\":\"%s\","
    "\"gw\":{\"latest\":\"%s\",\"newer\":%d},"
    "\"ncp\":{\"cur\":\"%s\",\"known\":%d,\"latest\":\"%s\",\"newer\":%d},"
    "\"job\":{\"t\":\"%s\",\"s\":\"%s\",\"cur\":%u,\"total\":%u,"
    "\"msg\":\"%s\"}}",
    Z2S_VERSION, Z2S_GW_ASSET_VARIANT, isHardwareCapableOfOta() ? 1 : 0,
    Z2S_otaNcpSupported() ? 1 : 0,
#if defined(USE_GEMINI_PROTOCOL_HOST)
    _zigbee_ncp_disabled ? 0 : 1,  // zb: Zigbee (and zb_storage) available
#else
    1,
#endif
    _enable_cloud_ota ? 1 : 0,
    Z2S_otaIsBusy() ? 1 : 0, st.checked ? 1 : 0, st.check_ok ? 1 : 0,
    check_err, st.gw_latest, st.gw_newer ? 1 : 0,
    ncp_cur, ncp_known ? 1 : 0, st.ncp_latest, st.ncp_newer ? 1 : 0,
    jobName(st.job), jobStateName(st.job_state),
    (unsigned)st.cur, (unsigned)st.total, msg);

  return (n > 0) ? (size_t)n : 0;
}

/*****************************************************************************/
// Supla SW update - Cloud "check" / "update" buttons and the GUI gateway
// update (CHECK_SW_UPDATE). Non-blocking: network work runs in the worker.
/*****************************************************************************/

class Z2sGitHubSwUpdate : public Supla::Device::SwUpdate {
 public:
  Z2sGitHubSwUpdate(SuplaDeviceClass *sdc,
                    const char *newUrl,
                    Supla::SwUpdateMode mode)
      : Supla::Device::SwUpdate(sdc, newUrl, mode) {}

  void iterate() override {
    if (!isStarted()) {
      return;
    }

    switch (mode) {

      case Supla::SwUpdateMode::PeriodicCheckAndUpdate:
        // GitHub updates are never installed automatically
        end(nullptr);
        return;

      case Supla::SwUpdateMode::OnlyCheck:
        iterateOnlyCheck();
        return;

      case Supla::SwUpdateMode::CheckAndUpdate:
        iterateCheckAndUpdate();
        return;

      default:
        end(nullptr);
        return;
    }
  }

 private:
  enum class Step : uint8_t { START, WAIT_CHECK, WAIT_INSTALL };

  Step step = Step::START;
  uint32_t job_seq = 0;
  size_t last_reported_bytes = SIZE_MAX;

  void end(const char *state_log) {
    if (state_log && sdc) {
      sdc->addLastStateLog(state_log);
    }
    finished = true;
    abort = true;
    retryAllowed = false;
  }

  bool refused(bool from_gui, bool only_check) {
    if (!_enable_cloud_ota && !from_gui) {
      if (only_check)
        notifyFinished(Supla::Device::SwUpdateResult::UP_TO_DATE);
      else
        notifyFinished(false, "Cloud OTA disabled in Web GUI");
      end("SW update: Cloud OTA disabled in Web GUI");
      return true;
    }
    if (!isHardwareCapableOfOta()) {
      notifyFinished(false, "Hardware not capable of OTA");
      end("SW update: hardware not capable of OTA");
      return true;
    }
    return false;
  }

  // starts the worker; false while another job runs (retried next iterate)
  bool startJob(OtaJob job, const char *msg) {
    // read before starting - a fast job may finish before startWorker returns
    uint32_t seq = snapshot().job_seq;
    if (!startWorker(job, msg)) {
      return false;
    }
    job_seq = seq;
    return true;
  }

  bool jobDone(OtaShared &st) {
    st = snapshot();
    return !Z2S_otaIsBusy() && st.job_seq != job_seq;
  }

  void iterateOnlyCheck() {
    OtaShared st;

    if (step == Step::START) {
      if (refused(false, true)) return;
      if (!startJob(OtaJob::CHECK, "Checking GitHub...")) return;
      step = Step::WAIT_CHECK;
      return;
    }

    if (!jobDone(st)) return;

    if (st.check_ok && st.gw_newer && st.gw_latest[0]) {

      size_t len = strlen(st.gw_latest) + 1;
      newVersion = new char[len];
      if (newVersion) {
        snprintf(newVersion, len, "%s", st.gw_latest);
      }

      char url[128];
      int written = snprintf(url, sizeof(url), "%stag/%s",
                             GITHUB_RELEASES_URL, st.gw_latest);
      if (written > 0 &&
          static_cast<size_t>(written + 1) < SUPLA_URL_PATH_MAXSIZE) {
        changelogUrl = new char[written + 1];
        if (changelogUrl) {
          snprintf(changelogUrl, written + 1, "%s", url);
        }
      }
      notifyFinished(true);
      end(nullptr);
    } else if (st.check_ok) {
      notifyFinished(Supla::Device::SwUpdateResult::UP_TO_DATE);
      end(nullptr);
    } else {
      notifyFinished(Supla::Device::SwUpdateResult::FAILED,
                     "GitHub check failed");
      end("SW update: GitHub check failed");
    }
  }

  void iterateCheckAndUpdate() {
    OtaShared st;

    if (step == Step::START) {
      uint32_t req_ms = s_gui_gw_request_ms;
      bool from_gui = (req_ms != 0) && ((millis() - req_ms) < 10000);

      if (refused(from_gui, false)) {
        s_gui_gw_request_ms = 0;
        if (from_gui) {
          finishJob(OtaJobState::FAILED, "Gateway update refused");
        }
        return;
      }

      // Security-only attempt (Cloud security update / SecurityOnly policy):
      // GitHub releases carry no security flag, so none qualifies.
      if (!from_gui && isSecurityOnly()) {
        notifyFinished(Supla::Device::SwUpdateResult::UP_TO_DATE);
        end("SW update: no security-only release on GitHub");
        return;
      }

      if (from_gui) {
        // the GUI already checked the version
        if (!startJob(OtaJob::GATEWAY, "Updating gateway...")) return;
        s_gui_gw_request_ms = 0;
        step = Step::WAIT_INSTALL;
      } else {
        if (!startJob(OtaJob::CHECK, "Checking GitHub...")) return;
        step = Step::WAIT_CHECK;
      }
      notifyProgress(0, 0);
      return;
    }

    if (step == Step::WAIT_CHECK) {
      if (!jobDone(st)) return;

      if (!st.check_ok) {
        notifyFinished(Supla::Device::SwUpdateResult::FAILED,
                       "GitHub check failed");
        end("SW update: GitHub check failed");
        return;
      }
      if (!st.gw_newer) {
        notifyFinished(Supla::Device::SwUpdateResult::UP_TO_DATE);
        end("SW update: firmware is already up to date");
        return;
      }
      if (!startJob(OtaJob::GATEWAY, "Updating gateway...")) return;
      step = Step::WAIT_INSTALL;
      return;
    }

    // WAIT_INSTALL
    st = snapshot();
    if (st.cur != last_reported_bytes) {
      last_reported_bytes = st.cur;
      notifyProgress(static_cast<uint32_t>(st.cur),
                     static_cast<uint32_t>(st.total));
    }

    if (!jobDone(st)) return;

    if (st.job_state == OtaJobState::SUCCESS) {
      notifyProgress(static_cast<uint32_t>(st.total),
                     static_cast<uint32_t>(st.total));
      notifyFinished(true);
      finished = true;   // SuplaDevice restarts the gateway
      abort = false;
    } else {
      notifyFinished(false, "GitHub OTA failed");
      end("SW update: GitHub OTA failed");
    }
  }
};

// Registered with SuplaDevice.setSwUpdateFactory() before SuplaDevice.begin()
Supla::Device::SwUpdate *Z2S_createSwUpdate(
    SuplaDeviceClass *sdc, const char *newUrl, Supla::SwUpdateMode mode) {
  return new Z2sGitHubSwUpdate(sdc, newUrl, mode);
}
