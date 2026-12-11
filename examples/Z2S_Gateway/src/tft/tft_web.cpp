// ============================================================================
// Z2S TFT - web layout editor routes and ESPUI tab
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY) && !defined(TFT_HOST_SIM)

#include <Arduino.h>
#include <memory>
#include <cstdarg>
#include <cstring>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <esp_heap_caps.h>

#include "../../Z2S_ESPUI.h"

#include "tft_web.h"
#include "tft_gateway.h"
#include "tft_z2s_bridge.h"
#include "tft_web_assets.h"

// ----------------------------------------------------------------------------
// PSRAM buffer owned by a chunked response (freed when the response ends)
// ----------------------------------------------------------------------------
struct TftWebBuf {
  char*  data = nullptr;
  size_t len  = 0;
  size_t cap  = 0;

  explicit TftWebBuf(size_t size) {
    data = static_cast<char*>(heap_caps_malloc(size, MALLOC_CAP_SPIRAM));
    cap  = data ? size : 0;
  }
  ~TftWebBuf() { if (data) heap_caps_free(data); }
  TftWebBuf(const TftWebBuf&) = delete;
  TftWebBuf& operator=(const TftWebBuf&) = delete;

  bool ok() const { return data != nullptr; }

  void put(const char* s, size_t n) {
    if (len + n >= cap) n = (cap > len + 1) ? cap - len - 1 : 0;
    memcpy(data + len, s, n);
    len += n;
    data[len] = '\0';
  }
  void put(const char* s) { put(s, strlen(s)); }
  __attribute__((format(printf, 2, 3))) void putf(const char* fmt, ...) {
    char tmp[64];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n > 0) put(tmp, (size_t)n < sizeof(tmp) ? (size_t)n : sizeof(tmp) - 1);
  }
  void putJsonStr(const char* s) {
    put("\"");
    for (; s && *s; ++s) {
      const uint8_t c = static_cast<uint8_t>(*s);
      if (c == '"' || c == '\\') { char e[2] = {'\\', (char)c}; put(e, 2); }
      else if (c < 0x20)         { putf("\\u%04x", c); }
      else                       { put(s, 1); }
    }
    put("\"");
  }
};

static void sendBuf(AsyncWebServerRequest* request, const char* type,
                    std::shared_ptr<TftWebBuf> buf) {
  AsyncWebServerResponse* resp = request->beginChunkedResponse(
      type, [buf](uint8_t* out, size_t max_len, size_t index) -> size_t {
        if (index >= buf->len) return 0;
        size_t n = buf->len - index;
        if (n > max_len) n = max_len;
        memcpy(out, buf->data + index, n);
        return n;
      });
  resp->addHeader("Cache-Control", "no-store");
  request->send(resp);
}

// ----------------------------------------------------------------------------
// POST staging (one upload at a time)
// ----------------------------------------------------------------------------
static uint8_t*               s_post_buf   = nullptr;
static size_t                 s_post_len   = 0;
static bool                   s_post_bad   = false;
static AsyncWebServerRequest* s_post_owner = nullptr;
static SemaphoreHandle_t      s_post_mtx   = nullptr;
static StaticSemaphore_t      s_post_mtx_buf;

static bool     s_routes_registered = false;
static bool     s_tab_built         = false;
static uint16_t s_tab_tft           = Control::noParent;

// ----------------------------------------------------------------------------
// GET /api/tft/channels
// ----------------------------------------------------------------------------
static void handleChannels(AsyncWebServerRequest* request) {
  static constexpr size_t JSON_CAP = 24 * 1024;   // 128 channels x ~150 B
  auto buf = std::make_shared<TftWebBuf>(JSON_CAP);
  if (!buf->ok()) {
    request->send(503, "text/plain", "Out of memory");
    return;
  }

  // channel -> device slot, device names (PSRAM scratch)
  struct Scratch {
    uint8_t ch_dev[256];
    char    dev_name[64][TFT_NAME_LEN];
  };
  Scratch* sc = static_cast<Scratch*>(heap_caps_calloc(1, sizeof(Scratch), MALLOC_CAP_SPIRAM));
  if (!sc) {
    request->send(503, "text/plain", "Out of memory");
    return;
  }
  memset(sc->ch_dev, 0xFF, sizeof(sc->ch_dev));

  TftDevSnap devs[8];
  const uint16_t dev_total = tftBridgeDeviceCount();
  for (uint16_t first = 0; first < dev_total; first += 8) {
    const uint8_t n = tftBridgeListDevices(first, devs, 8);
    if (n == 0) break;
    for (uint8_t i = 0; i < n; i++) {
      const uint8_t idx = devs[i].index;
      if (idx >= 64) continue;
      memcpy(sc->dev_name[idx], devs[i].name, TFT_NAME_LEN);
      uint8_t ids[16];
      const uint8_t m = tftBridgeListChannels(idx, 0, ids, 16);
      for (uint8_t k = 0; k < m; k++) sc->ch_dev[ids[k]] = idx;
    }
  }

  buf->put("{\"channels\":[");
  uint8_t  ids[16];
  bool     first_item = true;
  const uint16_t ch_total = tftBridgeChannelCount(-1);
  for (uint16_t first = 0; first < ch_total; first += 16) {
    const uint8_t n = tftBridgeListChannels(-1, first, ids, 16);
    if (n == 0) break;
    for (uint8_t i = 0; i < n; i++) {
      TftChSnap s;
      char name[TFT_NAME_LEN];
      tftBridgeReadChannel(ids[i], s);
      tftBridgeChannelName(ids[i], name, sizeof(name));
      if (!first_item) buf->put(",");
      first_item = false;
      buf->putf("{\"ch\":%u,\"kind\":%u,\"name\":", ids[i], s.kind);
      buf->putJsonStr(name);
      buf->put(",\"dev\":");
      const uint8_t d = sc->ch_dev[ids[i]];
      buf->putJsonStr(d < 64 ? sc->dev_name[d] : "local");
      buf->put("}");
    }
  }
  buf->put("]}");
  heap_caps_free(sc);

  sendBuf(request, "application/json", buf);
}

// ----------------------------------------------------------------------------
// GET / POST /api/tft/config
// ----------------------------------------------------------------------------
static void handleConfigGet(AsyncWebServerRequest* request) {
  auto buf = std::make_shared<TftWebBuf>(sizeof(TftConfigFile) + 1);
  if (!buf->ok()) {
    request->send(503, "text/plain", "Out of memory");
    return;
  }
  tftConfigCopyOut(*reinterpret_cast<TftConfigFile*>(buf->data));
  buf->len = sizeof(TftConfigFile);
  sendBuf(request, "application/octet-stream", buf);
}

static void handleConfigPostBody(AsyncWebServerRequest* request, uint8_t* data,
                                 size_t len, size_t index, size_t total) {
  if (!s_post_buf || !s_post_mtx) return;
  if (xSemaphoreTake(s_post_mtx, pdMS_TO_TICKS(200)) != pdTRUE) return;
  if (index == 0) {
    s_post_owner = request;
    s_post_len   = 0;
    s_post_bad   = (total != sizeof(TftConfigFile));
  }
  if (s_post_owner == request && !s_post_bad) {
    if (index + len > sizeof(TftConfigFile)) {
      s_post_bad = true;
    } else {
      memcpy(s_post_buf + index, data, len);
      if (index + len > s_post_len) s_post_len = index + len;
    }
  }
  xSemaphoreGive(s_post_mtx);
}

static void handleConfigPost(AsyncWebServerRequest* request) {
  if (!s_post_buf || !s_post_mtx) {
    request->send(503, "text/plain", "Editor buffer unavailable");
    return;
  }
  if (xSemaphoreTake(s_post_mtx, pdMS_TO_TICKS(500)) != pdTRUE) {
    request->send(503, "text/plain", "Busy");
    return;
  }
  const bool mine = (s_post_owner == request);
  const bool good = mine && !s_post_bad && s_post_len == sizeof(TftConfigFile);
  bool accepted = false;
  if (good) {
    accepted = tftGatewaySubmitConfig(*reinterpret_cast<TftConfigFile*>(s_post_buf));
  }
  s_post_owner = nullptr;
  s_post_len   = 0;
  xSemaphoreGive(s_post_mtx);

  if (!good) {
    request->send(400, "text/plain", "Expected 1296 bytes (TFT layout v1)");
  } else if (!accepted) {
    request->send(400, "text/plain", "Not a TFT layout v1 (magic / version)");
  } else {
    request->send(200, "text/plain", "Saved - the display reloads in a moment");
  }
}

// ----------------------------------------------------------------------------
// public
// ----------------------------------------------------------------------------
void tftWebRegisterRoutes() {
  AsyncWebServer* srv = ESPUI.WebServer();
  if (s_routes_registered || !srv) return;

  if (!s_post_mtx) s_post_mtx = xSemaphoreCreateMutexStatic(&s_post_mtx_buf);
  if (!s_post_buf) {
    s_post_buf = static_cast<uint8_t*>(
        heap_caps_malloc(sizeof(TftConfigFile), MALLOC_CAP_SPIRAM));
  }

  srv->on("/tft", HTTP_GET, [](AsyncWebServerRequest* request) {
    AsyncWebServerResponse* resp = request->beginResponse(
        200, "text/html", TFT_EDITOR_HTML_GZ, TFT_EDITOR_HTML_GZ_LEN);
    resp->addHeader("Content-Encoding", "gzip");
    resp->addHeader("Cache-Control", "no-store");
    request->send(resp);
  });

  srv->on("/api/tft/channels", HTTP_GET, handleChannels);
  srv->on("/api/tft/config", HTTP_GET, handleConfigGet);
  srv->on("/api/tft/config", HTTP_POST, handleConfigPost, nullptr,
          handleConfigPostBody);

  s_routes_registered = true;
  log_i("[TFT] web editor at /tft");
}

// Single-quoted, no newlines: fits the ESPUI label batch buffer like the
// Lua editor card does
static const char TFT_TAB_HTML[] PROGMEM =
    "<div style='text-align:left'>"
    "<a href='/tft' target='_blank' class='z2s-btn' style='display:inline-block;"
    "width:auto;margin-bottom:8px'>Open the layout editor in a new window</a>"
    "<iframe src='/tft' loading='lazy' style='width:100%;height:900px;border:0;"
    "border-radius:6px;background:#0f172a'></iframe></div>";

static_assert(sizeof(TFT_TAB_HTML) < 1120, "TFT_TAB_HTML must fit the ESPUI batch buffer");

void tftWebBuildTab() {
  if (s_tab_built) return;
  s_tab_tft = ESPUI.addControl(Control::Type::Tab, "TFT Display", "TFT Display",
                               Control::Color::Dark);
  uint16_t card = ESPUI.addControl(Control::Type::Label, "Display layout",
                                   TFT_TAB_HTML, Control::Color::Dark, s_tab_tft);
  ESPUI.setPanelWide(card, true);
  ESPUI.setElementStyle(card, "background-color: transparent;");
  s_tab_built = true;
}

#endif  // USE_TFT_DISPLAY && !TFT_HOST_SIM
