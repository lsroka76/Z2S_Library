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
#include "tft_images.h"
#include "tft_remote.h"
#include "tft_scenes.h"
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

static long queryInt(AsyncWebServerRequest* request, const char* name) {
  return request->hasParam(name) ? request->getParam(name)->value().toInt() : 0;
}

static bool     s_routes_registered = false;
static bool     s_tab_built         = false;
static uint16_t s_tab_tft           = Control::noParent;

// ----------------------------------------------------------------------------
// GET /api/tft/channels
// ----------------------------------------------------------------------------
static void handleChannels(AsyncWebServerRequest* request) {
  static constexpr size_t JSON_CAP = 48 * 1024;   // 128 channels x ~300 B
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
      if (s.ctl != TFT_CTL_NONE) buf->put(",\"ctl\":1");   // for the controller panel
      const uint8_t can = tftSceneActions(s);
      if (can) {                                           // for scenes: what it can do and is now
        TftSceneRow r;
        tftSceneRowNow(s, r);
        buf->putf(",\"style\":%u,\"set\":{\"can\":%u,\"act\":%u", s.style, can, s.online ? r.action : 0U);
        buf->putf(",\"lv\":%u,\"cct\":%u,\"rgb\":%lu", r.level, r.cct, static_cast<unsigned long>(r.rgb));
        buf->putf(",\"t\":%d,\"lo\":%d,\"hi\":%d}", r.temp, s.hvac_min, s.hvac_max);
        if (!s.online) buf->put(",\"off\":1");
      }
      buf->put("}");
    }
  }
  buf->put("]}");
  heap_caps_free(sc);

  sendBuf(request, "application/json", buf);
}

// ----------------------------------------------------------------------------
// Other gateways (tft_remote.h)
// ----------------------------------------------------------------------------
static void handleGateways(AsyncWebServerRequest* request) {
  auto buf = std::make_shared<TftWebBuf>(1024);
  if (!buf->ok()) {
    request->send(503, "text/plain", "Out of memory");
    return;
  }
  buf->putf("{\"key\":%d,\"gateways\":[", tftRemoteHasKey() ? 1 : 0);
  for (uint8_t gw = 1; gw <= TFT_REMOTE_MAX; ++gw) {
    char host[TFT_REMOTE_HOST_LEN];
    tftRemoteHost(gw, host, sizeof(host));
    const char* trouble = tftRemoteTrouble(gw);
    if (gw > 1) buf->put(",");
    buf->put("{\"host\":");
    buf->putJsonStr(host);
    buf->put(",\"trouble\":");
    buf->putJsonStr(host[0] && trouble ? trouble : "");
    buf->putf(",\"used\":%d}", tftRemoteInUse(gw) ? 1 : 0);
  }
  buf->put("]}");
  sendBuf(request, "application/json", buf);
}

static void handleGatewaysPost(AsyncWebServerRequest* request) {
  char hosts[TFT_REMOTE_MAX][TFT_REMOTE_HOST_LEN] = {};
  for (uint8_t k = 0; k < TFT_REMOTE_MAX; ++k) {
    const char name[3] = {'g', static_cast<char>('1' + k), '\0'};
    if (!request->hasParam(name)) continue;
    const String& v = request->getParam(name)->value();
    if (!tftRemoteCleanHost(hosts[k], v.c_str())) {
      request->send(400, "text/plain", "Not a gateway name or address");
      return;
    }
  }
  tftRemoteSetHosts(hosts);
  request->send(200, "text/plain", "Saved");
}

// ?gw=N&start=1 asks the gateway, then without start until state is 2 or 3
static void handleRemote(AsyncWebServerRequest* request) {
  const long gw = queryInt(request, "gw");
  if (gw < 1 || gw > TFT_REMOTE_MAX) {
    request->send(400, "text/plain", "gw = 1..4");
    return;
  }
  if (queryInt(request, "start")) tftRemoteRequestList(static_cast<uint8_t>(gw));
  auto buf = std::make_shared<TftWebBuf>(24 * 1024);
  if (!buf->ok()) {
    request->send(503, "text/plain", "Out of memory");
    return;
  }
  const uint8_t state = tftRemoteListState(static_cast<uint8_t>(gw));
  buf->putf("{\"state\":%u,\"channels\":[", state);
  if (state == TFT_REMOTE_LIST_READY) {
    TftRemoteItem it;
    for (uint16_t i = 0; tftRemoteListItem(static_cast<uint8_t>(gw), i, it); ++i) {
      buf->putf("%s{\"ch\":%u,\"kind\":%u,\"name\":", i ? "," : "", it.ch, it.kind);
      buf->putJsonStr(it.name);
      buf->put("}");
    }
  }
  buf->put("]}");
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
    request->send(400, "text/plain", "Wrong size, not a TFT layout v2");
  } else if (!accepted) {
    request->send(400, "text/plain", "Not a TFT layout v2 (magic / version)");
  } else {
    request->send(200, "text/plain", "Saved - the display reloads in a moment");
  }
}

// ----------------------------------------------------------------------------
// Scenes: the whole file, or one scene to try. On the async_tcp task, so the
// upload state needs no lock; tft_scenes.cpp takes a copy to loopTask.
// ----------------------------------------------------------------------------
static AsyncWebServerRequest* s_scn_owner = nullptr;
static uint8_t*               s_scn_buf   = nullptr;
static size_t                 s_scn_len   = 0;
static size_t                 s_scn_size  = 0;

static void sceneUploadEnd() {
  heap_caps_free(s_scn_buf);
  s_scn_buf   = nullptr;
  s_scn_owner = nullptr;
}

static void handleScenesGet(AsyncWebServerRequest* request) {
  auto buf = std::make_shared<TftWebBuf>(sizeof(TftSceneFile) + 1);
  if (!buf->ok() || !tftScenesCopyOut(*reinterpret_cast<TftSceneFile*>(buf->data))) {
    request->send(503, "text/plain", "Out of memory");
    return;
  }
  buf->len = sizeof(TftSceneFile);
  sendBuf(request, "application/octet-stream", buf);
}

static void sceneBody(AsyncWebServerRequest* request, uint8_t* data, size_t len,
                      size_t index, size_t total, size_t size) {
  if (index == 0) {
    if (s_scn_owner) return;                   // answered by sceneBodyGood()
    s_scn_owner = request;
    s_scn_len   = 0;
    s_scn_size  = size;
    request->onDisconnect([request]() { if (s_scn_owner == request) sceneUploadEnd(); });
    if (total == size) s_scn_buf = static_cast<uint8_t*>(heap_caps_malloc(size, MALLOC_CAP_SPIRAM));
  }
  if (s_scn_owner != request || !s_scn_buf) return;
  if (index != s_scn_len || index + len > s_scn_size) return;   // short: refused at the end
  memcpy(s_scn_buf + index, data, len);
  s_scn_len += len;
}

// false = answered
static bool sceneBodyGood(AsyncWebServerRequest* request) {
  if (s_scn_owner == request && s_scn_buf && s_scn_len == s_scn_size) return true;
  const bool busy = s_scn_owner && s_scn_owner != request;
  if (!busy) sceneUploadEnd();
  request->send(busy ? 503 : 400, "text/plain", busy ? "Another upload is running" : "Wrong size, not Z2S scenes");
  return false;
}

static void handleScenesBody(AsyncWebServerRequest* request, uint8_t* data, size_t len,
                             size_t index, size_t total) {
  sceneBody(request, data, len, index, total, sizeof(TftSceneFile));
}

static void handleScenesPost(AsyncWebServerRequest* request) {
  if (!sceneBodyGood(request)) return;
  const bool ok = tftScenesSubmit(*reinterpret_cast<TftSceneFile*>(s_scn_buf));
  sceneUploadEnd();
  request->send(ok ? 200 : 400, "text/plain", ok ? "Storing" : "Not Z2S scenes (magic / version)");
}

static void handleSceneTestBody(AsyncWebServerRequest* request, uint8_t* data, size_t len,
                                size_t index, size_t total) {
  sceneBody(request, data, len, index, total, sizeof(TftScene));
}

static void handleSceneTest(AsyncWebServerRequest* request) {
  if (!sceneBodyGood(request)) return;
  const bool ok = tftScenesTest(*reinterpret_cast<TftScene*>(s_scn_buf));
  sceneUploadEnd();
  request->send(ok ? 200 : 503, "text/plain", ok ? "Started" : "Out of memory");
}

// The last scene started, and whether the file is still being stored
static void handleSceneStatus(AsyncWebServerRequest* request) {
  auto buf = std::make_shared<TftWebBuf>(1024);
  if (!buf->ok()) {
    request->send(503, "text/plain", "Out of memory");
    return;
  }
  TftSceneRun r;
  tftScenesRead(r);
  buf->putf("{\"save\":%u,\"seq\":%lu,\"scene\":%u", tftScenesSaveState(), static_cast<unsigned long>(r.seq), r.scene);
  buf->putf(",\"state\":%u,\"total\":%u,\"sent\":%u", r.state, r.total, r.sent);
  buf->putf(",\"failed\":%u,\"rows\":[", r.failed);
  for (uint8_t i = 0; i < r.total; ++i) buf->putf("%s[%u,%u]", i ? "," : "", r.ch[i], r.result[i]);
  buf->put("]}");
  sendBuf(request, "application/json", buf);
}

// ----------------------------------------------------------------------------
// Pictures. Everything here runs on the async_tcp task, so the upload state
// needs no lock; tft_images.cpp takes the finished upload to loopTask.
// ----------------------------------------------------------------------------
static AsyncWebServerRequest* s_img_owner = nullptr;
static uint8_t*               s_img_px    = nullptr;
static size_t                 s_img_len   = 0;
static const char*            s_img_error = nullptr;
static TftImageInfo           s_img_info;

static void imageUploadEnd() {
  tftImageFree(s_img_px);
  s_img_px    = nullptr;
  s_img_owner = nullptr;
}

static void handleImages(AsyncWebServerRequest* request) {
  auto buf = std::make_shared<TftWebBuf>(4096);           // 16 x about 100 B
  if (!buf->ok()) {
    request->send(503, "text/plain", "Out of memory");
    return;
  }
  buf->put("{\"images\":[");
  bool first_item = true;
  for (uint8_t slot = 1; slot <= TFT_IMAGES_MAX; ++slot) {
    TftImageInfo i;
    if (!tftImageInfo(slot, i)) continue;
    if (!first_item) buf->put(",");
    first_item = false;
    buf->putf("{\"slot\":%u,\"name\":", slot);
    buf->putJsonStr(i.name);
    buf->putf(",\"w\":%u,\"h\":%u,\"alpha\":%u", i.w, i.h, i.alpha ? 1U : 0U);
    buf->putf(",\"packed\":%u}", static_cast<unsigned>(i.packed));
  }
  TftImagesStatus st;
  tftImagesStatus(st);
  buf->putf("],\"max\":%u,\"max_total\":%u", TFT_IMAGES_MAX, static_cast<unsigned>(st.max_total));
  buf->putf(",\"used\":%u", static_cast<unsigned>(st.used));
  buf->putf(",\"ram_free\":%u,\"busy\":%u,\"error\":", static_cast<unsigned>(st.ram_free), st.busy ? 1U : 0U);
  buf->putJsonStr(st.error);
  buf->put("}");
  sendBuf(request, "application/json", buf);
}

static void handleImageGet(AsyncWebServerRequest* request) {
  const long slot = queryInt(request, "slot");
  TftImageInfo info;
  if (slot < 1 || slot > TFT_IMAGES_MAX || !tftImageInfo(static_cast<uint8_t>(slot), info)) {
    request->send(404, "text/plain", "No such picture");
    return;
  }
  const size_t size = info.stored();
  AsyncWebServerResponse* resp = request->beginChunkedResponse(
      "application/octet-stream",
      [slot, size](uint8_t* out, size_t max_len, size_t index) -> size_t {
        if (index >= size) return 0;
        const size_t n = (size - index < max_len) ? size - index : max_len;
        return tftImageReadStored(static_cast<uint8_t>(slot), index, out, n);
      });
  resp->addHeader("Cache-Control", "no-store");
  request->send(resp);
}

static void handleImagePostBody(AsyncWebServerRequest* request, uint8_t* data,
                                size_t len, size_t index, size_t total) {
  if (index == 0) {
    if (s_img_owner) return;                   // answered by handleImagePost()
    s_img_owner = request;
    s_img_len   = 0;
    s_img_info  = TftImageInfo();
    request->onDisconnect([request]() { if (s_img_owner == request) imageUploadEnd(); });

    const long w = queryInt(request, "w"), h = queryInt(request, "h");
    s_img_info.w = (w > 0 && w <= TFT_IMG_MAX_W) ? w : 0;
    s_img_info.h = (h > 0 && h <= TFT_IMG_MAX_H) ? h : 0;
    s_img_info.alpha = queryInt(request, "alpha") != 0;
    const String name = request->hasParam("name") ? request->getParam("name")->value() : String();
    if (name.length() < sizeof(s_img_info.name)) strcpy(s_img_info.name, name.c_str());

    if (queryInt(request, "packed") == 1) s_img_info.packed = total;

    s_img_error = tftImageCheck(s_img_info);
    if (!s_img_error && total != s_img_info.stored()) s_img_error = "Wrong data size";
    if (!s_img_error) {
      s_img_px = tftImageAlloc(total);
      if (!s_img_px) s_img_error = "Not enough free PSRAM for this picture - use a smaller size";
    }
  }
  if (s_img_owner != request || !s_img_px) return;
  if (index != s_img_len || index + len > s_img_info.stored()) return;   // short: refused at the end
  memcpy(s_img_px + index, data, len);
  s_img_len += len;
}

static void handleImagePost(AsyncWebServerRequest* request) {
  if (s_img_owner != request) {
    request->send(s_img_owner ? 503 : 400, "text/plain",
                  s_img_owner ? "Another upload is running" : "No picture data");
    return;
  }
  const char* error = s_img_error;
  if (!error && s_img_len != s_img_info.stored()) error = "Upload incomplete";
  if (!error) error = tftImageSubmit(s_img_info, s_img_px);
  if (!error) s_img_px = nullptr;              // handed over
  imageUploadEnd();
  request->send(error ? 400 : 200, "text/plain", error ? error : "Storing");
}

static void handleImageDelete(AsyncWebServerRequest* request) {
  const long slot = queryInt(request, "slot");
  if (slot >= 1 && slot <= TFT_IMAGES_MAX && tftImageDelete(static_cast<uint8_t>(slot))) {
    request->send(200, "text/plain", "Deleting");
  } else {
    request->send(400, "text/plain", "No such picture, or the gateway is busy storing one");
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
  srv->on("/api/tft/gateways", HTTP_GET, handleGateways);
  srv->on("/api/tft/gateways", HTTP_POST, handleGatewaysPost);
  srv->on("/api/tft/remote", HTTP_GET, handleRemote);
  srv->on("/api/tft/config", HTTP_GET, handleConfigGet);
  srv->on("/api/tft/config", HTTP_POST, handleConfigPost, nullptr,
          handleConfigPostBody);
  srv->on("/api/tft/scenes", HTTP_GET, handleScenesGet);
  srv->on("/api/tft/scenes", HTTP_POST, handleScenesPost, nullptr, handleScenesBody);
  srv->on("/api/tft/scene_test", HTTP_POST, handleSceneTest, nullptr, handleSceneTestBody);
  srv->on("/api/tft/scene_status", HTTP_GET, handleSceneStatus);
  srv->on("/api/tft/images", HTTP_GET, handleImages);
  srv->on("/api/tft/image", HTTP_GET, handleImageGet);
  srv->on("/api/tft/image", HTTP_POST, handleImagePost, nullptr, handleImagePostBody);
  srv->on("/api/tft/image_delete", HTTP_POST, handleImageDelete);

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
