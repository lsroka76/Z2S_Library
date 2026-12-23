#include "Z2S_ESPUI.h"
#include "z2s_web_assets.h"
#include "z2s_auth.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "esp_random.h"
#include "esp_heap_caps.h"
#include <memory>

Z2S_ESPUIClass ESPUI;

/*****************************************************************************/
// Control buffer lock (see Z2S_ESPUI.h). Created on first use; a portMUX
// makes the creation safe if two tasks get here at the same time.

static SemaphoreHandle_t s_ui_mutex = nullptr;
static portMUX_TYPE s_ui_mutex_init_mux = portMUX_INITIALIZER_UNLOCKED;
static uint32_t s_ui_offtask_warn_ms = 0;
static volatile bool s_ui_mutex_failed = false;

// Returns nullptr only if the mutex could not be allocated (about 100 B).
// Callers then work without it - exactly as before the lock existed - so the
// GUI keeps working. There is no retry: a mutex appearing between a lock and
// its unlock would leave them unbalanced.
static SemaphoreHandle_t uiMutex() {
  if (s_ui_mutex) return s_ui_mutex;
  if (s_ui_mutex_failed) return nullptr;
  SemaphoreHandle_t m = xSemaphoreCreateRecursiveMutex();  // not inside the portMUX
  if (!m) {
    s_ui_mutex_failed = true;
    log_e("GUI control lock: out of memory - running without it until restart");
    return nullptr;
  }
  portENTER_CRITICAL(&s_ui_mutex_init_mux);
  if (!s_ui_mutex) {
    s_ui_mutex = m;
    m = nullptr;
  }
  portEXIT_CRITICAL(&s_ui_mutex_init_mux);
  if (m) vSemaphoreDelete(m);
  return s_ui_mutex;
}

void Z2S_uiLock() {
  // Writers must be loopTask. Anything else is a bug to fix with
  // addGUICommand(); say so in the log (at most every 10 s).
  TaskHandle_t loop_task = ESPUI.loopTask();
  if (loop_task && xTaskGetCurrentTaskHandle() != loop_task) {
    uint32_t now = millis();
    if (s_ui_offtask_warn_ms == 0 || (now - s_ui_offtask_warn_ms) > 10000) {
      s_ui_offtask_warn_ms = now ? now : 1;
      log_w("GUI control changed from task '%s' - only loopTask may change "
            "controls, use addGUICommand()", pcTaskGetName(nullptr));
    }
  }
  SemaphoreHandle_t m = uiMutex();
  if (m) xSemaphoreTakeRecursive(m, portMAX_DELAY);
}

void Z2S_uiUnlock() {
  if (s_ui_mutex) xSemaphoreGiveRecursive(s_ui_mutex);
}

bool Z2S_uiTryLock(uint32_t timeout_ms) {
  SemaphoreHandle_t m = uiMutex();
  // No mutex: report success so /api/ui still sends labels and values
  // (unprotected, as before the lock existed) instead of an empty page.
  // Z2S_uiUnlock() is then a no-op.
  if (!m) return true;
  return xSemaphoreTakeRecursive(m, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
}

namespace {

// WebSocket events are parsed in the async_tcp task and executed in loopTask.
// The entry carries the value sent by the browser, so async_tcp never writes
// to a BasicControl and never runs a GUI callback.
static constexpr uint8_t WS_EV_QUEUE_SIZE = 32;
static Z2S_WsQueuedEvent s_ev_queue[WS_EV_QUEUE_SIZE];
static volatile uint8_t s_ev_head = 0;
static volatile uint8_t s_ev_tail = 0;
static size_t s_ev_text_bytes = 0;   // text bytes held by queued events
static portMUX_TYPE s_ev_mux = portMUX_INITIALIZER_UNLOCKED;

#if Z2S_USE_PSRAM
// PSRAM, allocated on first use (EXT_RAM_BSS_ATTR is empty in this core).
// A function returning the array keeps sizeof(s_batch_buf) == 1360.
static char (&z2s_batchBuf())[1360] {
  static char (&buf)[1360] =
    *static_cast<char (*)[1360]>(z2s_gui_calloc(1, 1360));
  return buf;
}
#define s_batch_buf (z2s_batchBuf())
#else
static char s_batch_buf[1360];
#endif


static inline bool isCoalescableEvent(const Z2S_WsQueuedEvent &ev) {
  return (ev.kind == Z2S_WS_EV_CONTROL) &&
         (ev.cb_type == N_VALUE || ev.cb_type == S_VALUE ||
          ev.cb_type == T_VALUE);
}

// Called from async_tcp. Returns false if the queue is full or the queued text
// would exceed Z2S_WS_TEXT_BUDGET; the caller then still owns ev.text.
// If the newest queued entry is a value event for the same control, it is
// replaced (latest value wins) instead of adding a new entry; only the tail
// is merged, so the order relative to other events is kept.
// *stale_text receives a text buffer the caller must free() after the call
// (free() must not run inside the critical section).
static bool enqueueWsEvent(const Z2S_WsQueuedEvent &ev, char **stale_text) {
  bool queued = false;
  *stale_text = nullptr;
  portENTER_CRITICAL(&s_ev_mux);
  Z2S_WsQueuedEvent *merge_into = nullptr;
  if (isCoalescableEvent(ev) && s_ev_head != s_ev_tail) {
    uint8_t last = (s_ev_head + WS_EV_QUEUE_SIZE - 1) % WS_EV_QUEUE_SIZE;
    Z2S_WsQueuedEvent &prev = s_ev_queue[last];
    if (prev.kind == ev.kind && prev.id == ev.id && prev.cb_type == ev.cb_type) {
      merge_into = &prev;
    }
  }
  size_t freed = merge_into ? merge_into->text_len : 0;
  if (s_ev_text_bytes - freed + ev.text_len <= Z2S_WS_TEXT_BUDGET) {
    if (merge_into) {
      *stale_text = merge_into->text;
      *merge_into = ev;
      queued = true;
    } else {
      uint8_t next_head = (s_ev_head + 1) % WS_EV_QUEUE_SIZE;
      if (next_head != s_ev_tail) {
        s_ev_queue[s_ev_head] = ev;
        s_ev_head = next_head;
        queued = true;
      }
    }
    if (queued) s_ev_text_bytes = s_ev_text_bytes - freed + ev.text_len;
  }
  portEXIT_CRITICAL(&s_ev_mux);
  return queued;
}

static bool dequeueWsEvent(Z2S_WsQueuedEvent &out) {
  bool has_ev = false;
  portENTER_CRITICAL(&s_ev_mux);
  if (s_ev_tail != s_ev_head) {
    out = s_ev_queue[s_ev_tail];
    s_ev_queue[s_ev_tail].text = nullptr;
    s_ev_tail = (s_ev_tail + 1) % WS_EV_QUEUE_SIZE;
    s_ev_text_bytes -= out.text_len;
    has_ev = true;
  }
  portEXIT_CRITICAL(&s_ev_mux);
  return has_ev;
}

static void setControlStringLen(BasicControl *ctrl, const char *data, size_t len) {
  if (!ctrl) return;
  Z2S_UiLockGuard ui_lock;
  if (len > 2048) len = 2048;
  if (ctrl->str_buf == nullptr || len > ctrl->str_cap) {
    ctrl->reserve(z2s_strClassCap(len));
  }
  if (ctrl->str_buf) {
    size_t copy_len = (len <= ctrl->str_cap) ? len : ctrl->str_cap;
    if (copy_len > 0 && data) {
      memcpy(ctrl->str_buf, data, copy_len);
    }
    ctrl->str_buf[copy_len] = '\0';
    ctrl->int_val = strtol(ctrl->str_buf, nullptr, 10);
  }
}

// Emergency restart for POST /restart?force=1. The response is sent first;
// the reset happens from the esp_timer task, without touching loopTask state.
static void z2sHardRestartCb(void *) {
  esp_restart();
}

static void scheduleHardRestart(uint32_t delay_ms) {
  static esp_timer_handle_t restart_timer = nullptr;
  if (!restart_timer) {
    esp_timer_create_args_t args = {};
    args.callback = &z2sHardRestartCb;
    args.name = "z2s_restart";
    if (esp_timer_create(&args, &restart_timer) != ESP_OK) {
      esp_restart();
    }
  }
  esp_timer_stop(restart_timer);
  esp_timer_start_once(restart_timer, (uint64_t)delay_ms * 1000ULL);
}

// Every software restart (ESP.restart(), Supla soft restart, OTA, /restart)
// runs the ESP-IDF shutdown handlers first, while Wi-Fi is still up (Wi-Fi's
// own handler was registered earlier, so it runs later). Tell open pages, so
// they wait for the gateway and reload instead of keeping a dead connection.
static void z2sGuiShutdownHandler() {
  AsyncWebSocket *ws = ESPUI.WebSocket();
  if (!ws || ws->count() == 0) return;
  static const char msg[] = "{\"type\":\"restart\"}";
  ws->textAll(msg, sizeof(msg) - 1);
  if (!xPortInIsrContext() &&
      xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
    vTaskDelay(pdMS_TO_TICKS(Z2S_GUI_RESTART_NOTIFY_MS));   // let it go out
  }
}

/*****************************************************************************/
// Request guard helpers (see Z2S_GUI_REQUEST_GUARD in Z2S_ESPUI.h).

static Z2S_HostNames s_host_names;
static portMUX_TYPE s_host_names_mux = portMUX_INITIALIZER_UNLOCKED;

static Z2S_HostNames hostNamesCopy() {
  Z2S_HostNames n;
  portENTER_CRITICAL(&s_host_names_mux);
  n = s_host_names;
  portEXIT_CRITICAL(&s_host_names_mux);
  return n;
}

static inline char lowerAscii(char c) {
  return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
}

static inline bool isAsciiDigit(char c) { return c >= '0' && c <= '9'; }

// Case-insensitive: s[0..n) == z (NUL-terminated).
static bool equalsNoCase(const char *s, size_t n, const char *z) {
  size_t i = 0;
  for (; i < n; i++) {
    if (z[i] == '\0' || lowerAscii(s[i]) != lowerAscii(z[i])) return false;
  }
  return z[i] == '\0';
}

// Case-insensitive: s[0..n) starts with z (NUL-terminated).
static size_t prefixNoCase(const char *s, size_t n, const char *z) {
  size_t i = 0;
  for (; z[i] != '\0'; i++) {
    if (i >= n || lowerAscii(s[i]) != lowerAscii(z[i])) return 0;
  }
  return i;
}

// Four decimal octets, no leading zeros - the only IPv4 form browsers send.
static bool isDottedQuad(const char *s, size_t n) {
  size_t i = 0;
  for (int part = 0; part < 4; part++) {
    size_t start = i;
    unsigned value = 0;
    while (i < n && isAsciiDigit(s[i]) && i - start < 3) {
      value = value * 10 + (unsigned)(s[i] - '0');
      i++;
    }
    size_t len = i - start;
    if (len == 0 || value > 255 || (len > 1 && s[start] == '0')) return false;
    if (part < 3) {
      if (i >= n || s[i] != '.') return false;
      i++;
    }
  }
  return i == n;
}

struct HostView {
  const char *name;   // host without port and without one trailing dot
  size_t len;
  bool ip;            // IPv4 or [IPv6] literal
};

// Parses an HTTP authority ("host", "host:port", "[v6]:port"). Returns false
// for anything a browser would not send.
static bool parseAuthority(const char *s, size_t n, HostView &out) {
  while (n && (*s == ' ' || *s == '\t')) { s++; n--; }
  while (n && (s[n - 1] == ' ' || s[n - 1] == '\t')) n--;
  if (n == 0 || n > 262) return false;

  const char *end = s + n;
  const char *host_end;
  out.name = s;
  out.ip = false;

  if (*s == '[') {
    const char *close = static_cast<const char *>(memchr(s, ']', n));
    if (!close || close == s + 1) return false;
    for (const char *p = s + 1; p < close; p++) {
      char c = lowerAscii(*p);
      if (!(isAsciiDigit(c) || (c >= 'a' && c <= 'f') || c == ':' || c == '.'))
        return false;
    }
    host_end = close + 1;
    out.ip = true;
  } else {
    const char *colon = static_cast<const char *>(memchr(s, ':', n));
    host_end = colon ? colon : end;
  }
  out.len = (size_t)(host_end - s);

  if (host_end < end) {                 // ":port"
    if (*host_end != ':') return false;
    const char *p = host_end + 1;
    if (p == end || end - p > 5) return false;
    unsigned port = 0;
    for (; p < end; p++) {
      if (!isAsciiDigit(*p)) return false;
      port = port * 10 + (unsigned)(*p - '0');
    }
    if (port == 0 || port > 65535) return false;
  }
  if (out.ip) return true;

  if (out.len && out.name[out.len - 1] == '.') out.len--;   // root dot
  if (out.len == 0 || out.len > 253) return false;

  bool numeric = true;
  for (size_t i = 0; i < out.len; i++) {
    char c = out.name[i];
    bool alnum = isAsciiDigit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    if (!(alnum || c == '-' || c == '_' || c == '.')) return false;
    if (c == '.' && (i == 0 || out.name[i - 1] == '.')) return false;
    if (c != '.' && !isAsciiDigit(c)) numeric = false;
  }
  if (out.name[out.len - 1] == '.') return false;
  if (numeric) {
    out.ip = isDottedQuad(out.name, out.len);
    return out.ip;
  }
  return true;
}

static bool isAnyHost(const Z2S_HostNames &names) {
  return names.extra[0] == '*' && names.extra[1] == '\0';
}

static const char Z2S_GUARD_URL[] = "/__z2s/blocked";

// Non-GET requests and WebSocket handshakes act on the gateway; a cross-site
// GET can only fetch, and the browser keeps the answer from the other site.
static bool guardChecksOrigin(AsyncWebServerRequest *request) {
  WebRequestMethod m = request->method();
  return (m != AsyncWebRequestMethod::HTTP_GET &&
          m != AsyncWebRequestMethod::HTTP_HEAD) ||
         request->hasHeader("Upgrade");
}

static void guardLog(const char *what, const char *value, const char *url) {
  static uint32_t last_ms = 0;
  uint32_t now = millis();
  if (last_ms != 0 && (now - last_ms) < 10000) return;
  last_ms = now ? now : 1;
  log_w("GUI: blocked request to %.48s - %s '%.64s' not allowed", url, what,
        value);
}

// Longest body of POST /login: "p=" + 32 bytes, each up to 3 ("%C5")
static constexpr size_t LOGIN_BODY_MAX = 128;

// Without a password everything is open. With one, a request needs the login
// cookie; only POST /login works without it. Checked here and not in the
// handlers or a middleware: those run after an upload has been written.
static bool loginAllows(AsyncWebServerRequest *request) {
  if (!Z2S_authHasPassword()) return true;
  if (request->method() == AsyncWebRequestMethod::HTTP_POST &&
      request->url() == "/login" && request->contentLength() <= LOGIN_BODY_MAX)
    return true;
  return request->hasHeader("Cookie") &&
         Z2S_authCookieValid(request->header("Cookie").c_str());
}

static void sendLoginCookie(AsyncWebServerRequest *request, const char *token,
                            uint32_t seconds) {
  AsyncWebServerResponse *response = request->beginResponse(204);
  if (!response) return;
  char cookie[Z2S_Auth::TOKEN_LEN + 96];
  snprintf(cookie, sizeof(cookie),
           "%s=%s; Path=/; Max-Age=%lu; HttpOnly; SameSite=Lax",
           Z2S_Auth::COOKIE_NAME, token, (unsigned long)seconds);
  response->addHeader("Set-Cookie", cookie);
  response->addHeader("Cache-Control", "no-store");
  request->send(response);
}

static void sendLoginNeeded(AsyncWebServerRequest *request) {
  AsyncWebServerResponse *response;
  if (request->method() == AsyncWebRequestMethod::HTTP_GET &&
      request->hasHeader("Accept") &&
      request->header("Accept").indexOf("text/html") >= 0) {
    response = request->beginResponse(401, "text/html", Z2S_LOGIN_HTML_GZ,
                                      Z2S_LOGIN_HTML_GZ_LEN);
    if (response) response->addHeader("Content-Encoding", "gzip");
  } else {
    response = request->beginResponse(
      401, "text/plain", "Log in first: reload the page");
  }
  if (!response) return;
  response->addHeader("Cache-Control", "no-store");
  response->addHeader("Connection", "close");
  request->send(response);
}

// Runs for every request when its headers are complete, before a handler is
// chosen, so a blocked upload never reaches its upload callback. A blocked
// request is sent to Z2S_GUARD_URL. Keep this the last rewrite: the last
// matching rewrite decides the URL.
class Z2S_GuardRewrite : public AsyncWebRewrite {
 public:
  Z2S_GuardRewrite() : AsyncWebRewrite("", Z2S_GUARD_URL) {}

  bool match(AsyncWebServerRequest *request) override {
#if Z2S_GUI_REQUEST_GUARD
    if (!ESPUI.requestHostAllowed(request)) {
      guardLog("host", request->host().c_str(), request->url().c_str());
      return true;
    }
    if (guardChecksOrigin(request) && !ESPUI.requestOriginAllowed(request)) {
      guardLog("origin", request->header("Origin").c_str(),
               request->url().c_str());
      return true;
    }
#endif
    return !loginAllows(request);
  }
};

// Copies the Host header for display, keeping only characters that can be
// in a host name (the page is HTML).
static void copyHostForPage(char *out, size_t out_size, const char *host) {
  size_t o = 0;
  for (; host && *host && o + 1 < out_size; host++) {
    char c = *host;
    bool ok = isAsciiDigit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              c == '-' || c == '_' || c == '.' || c == ':' || c == '[' ||
              c == ']';
    out[o++] = ok ? c : '?';
  }
  out[o] = '\0';
}

static void sendHostBlockedPage(AsyncWebServerRequest *request) {
  char host[Z2S_HOST_NAME_MAX + 1];
  copyHostForPage(host, sizeof(host), request->host().c_str());

  // Addresses that do work: the IP this connection came in on (IPv4 only,
  // network byte order) and the mDNS name.
  char ip[24] = "";
  AsyncClient *client = request->client();
  uint32_t addr = client ? client->getLocalAddress() : 0;
  if (addr) {
    uint16_t port = client->getLocalPort();
    int n = snprintf(ip, sizeof(ip), "%u.%u.%u.%u", (unsigned)(addr & 0xFF),
                     (unsigned)((addr >> 8) & 0xFF),
                     (unsigned)((addr >> 16) & 0xFF),
                     (unsigned)((addr >> 24) & 0xFF));
    if (port != 80 && port != 0 && n > 0 && (size_t)n < sizeof(ip))
      snprintf(ip + n, sizeof(ip) - n, ":%u", (unsigned)port);
  }
  char mdns[sizeof(Z2S_HostNames::mdns) + 8] = "";
  {
    Z2S_HostNames names = hostNamesCopy();
    if (names.mdns[0]) {
      char name[sizeof(names.mdns)];
      copyHostForPage(name, sizeof(name), names.mdns);
      snprintf(mdns, sizeof(mdns), "%s.local", name);
    }
  }

  static const char head[] =
    "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
    "<meta name=\"viewport\" content=\"width=device-width\">"
    "<title>Z2S Gateway - address not allowed</title></head>"
    "<body style=\"font-family:sans-serif;max-width:42em;margin:2em auto;"
    "padding:0 1em\"><h2>Z2S Gateway: this address is not allowed</h2>"
    "<p>The gateway was opened as <b>%s</b>, which is not one of its own "
    "names. Unknown names are blocked so that websites cannot reach the "
    "gateway through your browser (DNS rebinding).</p><p>Open it as ";
  static const char link[] = "<a href=\"http://%s/\">http://%s/</a>";
  static const char tail[] =
    ".</p><p>If you use your own DNS name or a reverse proxy, open the "
    "gateway as above and enter that name in <i>Gateway settings &rarr; "
    "Extra allowed host name</i>.</p></body></html>";

  const size_t cap = sizeof(head) + sizeof(host) + 2 * sizeof(link) +
                     2 * sizeof(ip) + 2 * sizeof(mdns) + sizeof(tail) + 16;
  char *page = static_cast<char *>(malloc(cap));
  if (!page) {
    request->send(403, "text/plain", "Host not allowed");
    return;
  }
  size_t len = 0;
  auto put = [&](int n) {
    if (n > 0) len += (size_t)n;
    if (len >= cap) len = cap - 1;
  };
  put(snprintf(page, cap, head, host[0] ? host : "(no name)"));
  if (ip[0]) put(snprintf(page + len, cap - len, link, ip, ip));
  if (ip[0] && mdns[0]) put(snprintf(page + len, cap - len, " or "));
  if (mdns[0]) put(snprintf(page + len, cap - len, link, mdns, mdns));
  if (!ip[0] && !mdns[0]) put(snprintf(page + len, cap - len, "its IP address"));
  put(snprintf(page + len, cap - len, "%s", tail));

  AsyncWebServerResponse *response = request->beginResponse(403, "text/html", page);
  free(page);
  if (!response) return;
  response->addHeader("Cache-Control", "no-store");
  response->addHeader("Connection", "close");
  request->send(response);
}

// Answers requests the guard sent to Z2S_GUARD_URL. Registered before every
// other handler so nothing else can claim that URL.
class Z2S_GuardRejectHandler : public AsyncWebHandler {
 public:
  bool canHandle(AsyncWebServerRequest *request) const override {
    return request->url() == Z2S_GUARD_URL;
  }

  // The body of a blocked request (an upload, say) is read and dropped.
  bool isRequestHandlerTrivial() const override { return true; }

  void handleRequest(AsyncWebServerRequest *request) override {
#if Z2S_GUI_REQUEST_GUARD
    if (!ESPUI.requestHostAllowed(request)) {
      sendHostBlockedPage(request);
      return;
    }
    if (!guardChecksOrigin(request) || ESPUI.requestOriginAllowed(request)) {
      sendLoginNeeded(request);
      return;
    }
    AsyncWebServerResponse *response = request->beginResponse(
      403, "text/plain", "Cross-site request blocked by the Z2S gateway");
    if (!response) return;
    response->addHeader("Connection", "close");
    request->send(response);
#else
    sendLoginNeeded(request);
#endif
  }
};

} // namespace

/*****************************************************************************/

void Z2S_normalizeHostName(const char *in, char *out, size_t out_size) {
  if (!out || out_size == 0) return;
  out[0] = '\0';
  if (!in) return;
  while (*in == ' ' || *in == '\t') in++;
  const char *scheme = strstr(in, "://");
  if (scheme) in = scheme + 3;
  size_t n = strcspn(in, "/?# \t");
  if (n && in[0] != '[') {
    const char *colon = static_cast<const char *>(memchr(in, ':', n));
    if (colon) n = (size_t)(colon - in);
  }
  if (n && in[n - 1] == '.') n--;
  if (n >= out_size) n = out_size - 1;
  memcpy(out, in, n);
  out[n] = '\0';
}

bool Z2S_hostAllowed(const char *host, const Z2S_HostNames &names) {
  if (!host || host[0] == '\0') return true;      // no Host: not a browser
  HostView h;
  if (!parseAuthority(host, strlen(host), h)) return false;
  if (h.ip) return true;           // DNS rebinding always arrives as a name
  if (isAnyHost(names)) return true;
  if (equalsNoCase(h.name, h.len, "localhost")) return true;
  // mDNS names are answered on the local network only.
  if (h.len > 6 && equalsNoCase(h.name + h.len - 6, 6, ".local")) return true;
  if (names.mdns[0] && equalsNoCase(h.name, h.len, names.mdns)) return true;
  // Network host names carry the MAC, so they are not guessable; a router
  // may add its own domain ("name.lan", "name.fritz.box").
  for (size_t i = 0; i < Z2S_HOST_NET_NAMES; i++) {
    size_t p = names.net[i][0] ? prefixNoCase(h.name, h.len, names.net[i]) : 0;
    if (p && (p == h.len || h.name[p] == '.')) return true;
  }
  if (names.extra[0] && equalsNoCase(h.name, h.len, names.extra)) return true;
  return false;
}

bool Z2S_originAllowed(const char *origin, const char *host,
                       const Z2S_HostNames &names) {
  if (!origin || origin[0] == '\0') return true;  // not a cross-site browser request
  const char *sep = strstr(origin, "://");
  if (!sep) return false;                         // includes "null"
  const char *auth = sep + 3;
  size_t auth_len = strlen(auth);
  if (auth_len && auth[auth_len - 1] == '/') auth_len--;
  if (auth_len == 0) return false;
  // Same site: the page's own address is the one this request was sent to.
  if (host && strlen(host) == auth_len && equalsNoCase(auth, auth_len, host))
    return true;
  // A reverse proxy that rewrites Host: the page came from the extra name.
  if (names.extra[0] && !isAnyHost(names)) {
    HostView o;
    if (parseAuthority(auth, auth_len, o) && !o.ip &&
        equalsNoCase(o.name, o.len, names.extra))
      return true;
  }
  return false;
}

void Z2S_ESPUIClass::setHostNames(const Z2S_HostNames &names) {
  Z2S_HostNames n;
  Z2S_normalizeHostName(names.mdns, n.mdns, sizeof(n.mdns));
  for (size_t i = 0; i < Z2S_HOST_NET_NAMES; i++)
    Z2S_normalizeHostName(names.net[i], n.net[i], sizeof(n.net[i]));
  Z2S_normalizeHostName(names.extra, n.extra, sizeof(n.extra));
  portENTER_CRITICAL(&s_host_names_mux);
  s_host_names = n;
  portEXIT_CRITICAL(&s_host_names_mux);
  log_i("GUI host names: mdns '%s', net '%s' '%s', extra '%s'", n.mdns,
        n.net[0], n.net[1], n.extra);
}

bool Z2S_ESPUIClass::requestHostAllowed(AsyncWebServerRequest *request) const {
  Z2S_HostNames n = hostNamesCopy();
  return Z2S_hostAllowed(request->host().c_str(), n);
}

bool Z2S_ESPUIClass::requestOriginAllowed(AsyncWebServerRequest *request) const {
  if (!request->hasHeader("Origin")) return true;
  Z2S_HostNames n = hostNamesCopy();
  return Z2S_originAllowed(request->header("Origin").c_str(),
                           request->host().c_str(), n);
}

// State of one GET /api/ui response. Each request gets its own (heap, about
// 1.4 KB, freed with the response), so concurrent page loads - several tabs
// reloading after a restart - and flush() never share a buffer.
struct Z2S_UiStreamState {
  size_t ctrl_idx;
  size_t stage_len;
  size_t stage_off;
  char stage[1360];
};

static bool appendEscapedJson(char *buf, size_t max_len, size_t &off, const char *str) {
  if (!str) return true;
  while (*str) {
    if (off + 6 >= max_len) return false;
    char c = *str++;
    if (c == '"' || c == '\\') { buf[off++] = '\\'; buf[off++] = c; }
    else if (c == '\n') { buf[off++] = '\\'; buf[off++] = 'n'; }
    else if (c == '\r') { buf[off++] = '\\'; buf[off++] = 'r'; }
    else if (c == '\t') { buf[off++] = '\\'; buf[off++] = 't'; }
    else if ((uint8_t)c >= 0x20) { buf[off++] = c; }
  }
  buf[off] = '\0';
  return true;
}

/*****************************************************************************/

static bool appendFmt(
  char *buf, size_t max_len, size_t &off, const char *fmt, ...) {
  if (off >= max_len) return false;
  va_list args;
  va_start(args, fmt);
  int n = vsnprintf(buf + off, max_len - off, fmt, args);
  va_end(args);
  if (n < 0 || (size_t)n >= (max_len - off)) return false;
  off += n;
  return true;
}

/*****************************************************************************/

// main GUI page: web/index.html, gzip in z2s_web_assets.h

/*****************************************************************************/

bool Z2S_ESPUIClass::_ensureChunk(uint16_t idx) {
  uint16_t chunk = idx / Z2S_CONTROLS_CHUNK;
  if (chunk >= Z2S_CONTROLS_CHUNKS) return false;
  if (_chunks[chunk]) return true;
  void *raw = z2s_gui_malloc(sizeof(BasicControl) * Z2S_CONTROLS_CHUNK);
  if (!raw) {
    log_e("Failed to allocate controls chunk %u (%u B)", chunk,
          (unsigned)(sizeof(BasicControl) * Z2S_CONTROLS_CHUNK));
    return false;
  }
  BasicControl *block = static_cast<BasicControl *>(raw);
  for (uint16_t i = 0; i < Z2S_CONTROLS_CHUNK; i++) {
    new (&block[i]) BasicControl();
  }
  // Publish the chunk before any id in it becomes visible (async_tcp reads).
  __atomic_store_n(&_chunks[chunk], block, __ATOMIC_RELEASE);
  _chunk_count = chunk + 1;
  return true;
}

/*****************************************************************************/

void Z2S_ESPUIClass::begin(
  const char *title, const char *username, const char *password, uint16_t port) {

  //Z2S_PsramScope psram_scope;
  // ... existing begin() code ...


  if (title) _ui_title = title;

  // Events that arrive before the first loop() are queued, not reported busy.
  _last_loop_ms = millis();

  if (_boot_id == 0) {
    _boot_id = esp_random();
    if (_boot_id == 0) _boot_id = 1;
  }

  // Create the control lock now, while memory is plentiful, rather than on
  // the first setter call; a failure is logged by uiMutex().
  uiMutex();

  static bool shutdown_handler_registered = false;
  if (!shutdown_handler_registered) {
    shutdown_handler_registered = true;
    esp_err_t err = esp_register_shutdown_handler(&z2sGuiShutdownHandler);
    if (err != ESP_OK)
      log_w("GUI: no restart notice for open pages (shutdown handler: %d)", (int)err);
  }

  if (!_server) {
    _server = new AsyncWebServer(port);

    // First handler, so no other route can claim the guard's URL.
    _server->addHandler(new Z2S_GuardRejectHandler());
    _server->addRewrite(new Z2S_GuardRewrite());

    _ws = new AsyncWebSocket("/ws");

    _ws->onEvent([this](AsyncWebSocket *server, AsyncWebSocketClient *client,
                        AwsEventType type, void *arg, uint8_t *data, size_t len) {
      this->_handleWsEvent(server, client, type, arg, data, len);
    });

    _server->addHandler(_ws);

    _server->on("/", HTTP_GET, [](AsyncWebServerRequest *request) {
      AsyncWebServerResponse *response =
        request->beginResponse(200, "text/html", Z2S_INDEX_HTML_GZ,
                               Z2S_INDEX_HTML_GZ_LEN);
      response->addHeader("Content-Encoding", "gzip");
      response->addHeader("Cache-Control", "no-store, no-cache, must-revalidate");
      response->addHeader("Connection", "close");
      request->send(response);
    });

    // Restart that keeps working when loopTask is stuck.
    //   POST /restart          graceful (SuplaDevice soft restart via loopTask)
    //                          if the loop is responsive, else 409 + stalled_ms
    //   POST /restart?force=1  immediate esp_restart(), no state save
    _server->on("/restart", HTTP_POST, [this](AsyncWebServerRequest *request) {
      // Also checked by the request guard; kept for builds without it.
      if (!requestOriginAllowed(request)) {
        request->send(403, "text/plain", "Cross-origin request rejected");
        return;
      }
      const AsyncWebParameter *force_param = request->getParam("force");
      bool force = force_param && force_param->value() == "1";
      uint32_t stalled_ms = loopStalledMs();
      char body[80];

      if (!force) {
        if (stalled_ms < Z2S_GUI_RESTART_GRACEFUL_MS && _on_restart_request) {
          _restart_requested = true;
          log_i("/restart: graceful restart requested");
          request->send(202, "application/json", "{\"restart\":\"scheduled\"}");
        } else {
          snprintf(body, sizeof(body),
                   "{\"restart\":\"refused\",\"stalled_ms\":%lu}",
                   (unsigned long)stalled_ms);
          request->send(409, "application/json", body);
        }
        return;
      }

      log_w("/restart?force=1: hard restart (loop quiet for %lu ms)",
            (unsigned long)stalled_ms);
      AsyncWebServerResponse *response =
        request->beginResponse(200, "application/json", "{\"restart\":\"now\"}");
      response->addHeader("Connection", "close");
      request->send(response);
      scheduleHardRestart(500);
    });

    // Gateway password (z2s_auth.h). The guard lets only this one through
    // without a login.
    _server->on("/login", HTTP_POST, [](AsyncWebServerRequest *request) {
      const AsyncWebParameter *p = request->getParam("p", true);
      char token[Z2S_Auth::TOKEN_LEN + 1];
      uint32_t locked = 0;
      if (Z2S_authHasPassword()) {
        switch (Z2S_authLogin(p ? p->value().c_str() : "", token, &locked)) {
          case Z2S_LoginResult::OK:
            break;
          case Z2S_LoginResult::WRONG:
            request->send(403, "text/plain", "Wrong password");
            return;
          case Z2S_LoginResult::LOCKED: {
            char text[72];
            snprintf(text, sizeof(text),
                     "Too many wrong passwords. Try again in %lu s.",
                     (unsigned long)locked);
            request->send(429, "text/plain", text);
            return;
          }
        }
      } else {
        token[0] = '\0';   // removed meanwhile: nothing to log in to
      }
      sendLoginCookie(request, token, Z2S_Auth::LOGIN_SECONDS);
    });

    _server->on("/logout", HTTP_POST, [](AsyncWebServerRequest *request) {
      sendLoginCookie(request, "", 0);
    });

    // 204 if this browser may use the GUI, else the guard's 401: a page that
    // can't open its WebSocket asks here why.
    _server->on("/auth", HTTP_GET, [](AsyncWebServerRequest *request) {
      request->send(204);
    });

    _server->on("/favicon.ico", HTTP_GET, [](AsyncWebServerRequest *request) {
      AsyncWebServerResponse *response = request->beginResponse(204);
      response->addHeader("Connection", "close");
      request->send(response);
    });

    _server->on("/api/ui", HTTP_GET, [this](AsyncWebServerRequest *request) {
      auto *raw = static_cast<Z2S_UiStreamState *>(
        z2s_gui_calloc(1, sizeof(Z2S_UiStreamState)));
      if (!raw) {
        log_e("/api/ui: out of memory");
        request->send(503, "text/plain", "Out of memory, retry");
        return;
      }
      // Freed when the response (and with it this lambda) is destroyed.
      std::shared_ptr<Z2S_UiStreamState> st(raw, [](Z2S_UiStreamState *p) { free(p); });
      AsyncWebServerResponse *response = request->beginChunkedResponse(
        "application/json",
        [this, st](uint8_t *buffer, size_t maxLen, size_t /*index*/) -> size_t {
          return this->_fillUiLayoutChunk(buffer, maxLen, *st);
        });
      response->addHeader("Cache-Control", "no-store");
      response->addHeader("Connection", "close");
      request->send(response);
    });

    _server->onNotFound([](AsyncWebServerRequest *request) {
      request->redirect("/");
    });
  }

  _server->begin();
  log_i("Z2S_ESPUI started with %u controls (%u chunks, %u B)",
        _control_count, _chunk_count,
        (unsigned)(_chunk_count * Z2S_CONTROLS_CHUNK * sizeof(BasicControl)));
}

/*****************************************************************************/

size_t Z2S_ESPUIClass::_fillUiLayoutChunk(
  uint8_t *buffer, size_t maxLen, Z2S_UiStreamState &st) {

  if (maxLen == 0) return 0;
  char *out = reinterpret_cast<char *>(buffer);
  size_t out_off = 0;

  while (out_off < maxLen) {
    // 1. Drain any staged bytes that didn't fit in the previous TCP window
    if (st.stage_off < st.stage_len) {
      size_t avail = st.stage_len - st.stage_off;
      size_t room = maxLen - out_off;
      size_t copy_n = (avail < room) ? avail : room;
      memcpy(out + out_off, st.stage + st.stage_off, copy_n);
      out_off += copy_n;
      st.stage_off += copy_n;
      continue;
    }

    // 2. Check if all controls and closing "]}" have been emitted
    if (st.ctrl_idx > _control_count) {
      break;
    }

    // 3. Format next piece into st.stage (1360 B)
    st.stage_len = 0;
    st.stage_off = 0;

    if (st.ctrl_idx == 0) {
      appendFmt(st.stage, sizeof(st.stage), st.stage_len, "{\"title\":\"");
      appendEscapedJson(st.stage, sizeof(st.stage), st.stage_len, _ui_title);
      appendFmt(st.stage, sizeof(st.stage), st.stage_len, "\",\"boot\":\"%08lx\",\"auth\":%u,\"controls\":[",
                (unsigned long)_boot_id, Z2S_authHasPassword() ? 1u : 0u);
    }

    if (st.ctrl_idx < _control_count) {
      const BasicControl &c = _ctrlAt(st.ctrl_idx);
      size_t saved_len = st.stage_len;

      // This runs in async_tcp while loopTask may be changing the control's
      // buffers: copy it under the control lock. If the lock isn't free within
      // 50 ms, send the control without label/value instead of blocking
      // async_tcp; the page gets the value with the next update.
      bool locked = Z2S_uiTryLock(50);

      bool ok = locked && appendFmt(
        st.stage, sizeof(st.stage), st.stage_len,
        "%s{\"id\":%u,\"t\":%u,\"p\":%u,\"c\":%u,\"e\":%u,\"w\":%u,\"f\":%u,\"r\":%u,\"k\":%u,\"l\":\"",
        (st.ctrl_idx == 0) ? "" : ",",
        c.id, (uint8_t)c.type, c.parent_id, (uint8_t)c.color,
        c.enabled ? 1 : 0, c.wide_panel ? 1 : 0,
        c.control_flags, c.rows, c.cols);

      ok = ok && appendEscapedJson(st.stage, sizeof(st.stage), st.stage_len, c.label);
      ok = ok && appendFmt(st.stage, sizeof(st.stage), st.stage_len, "\",\"v\":\"");

      if (c.control_flags & CONTROL_FLAG_PASSWORD) {
        // typed but not saved yet: not for other windows
      } else if (c.str_buf || c.static_str_val) {
        ok = ok && appendEscapedJson(st.stage, sizeof(st.stage), st.stage_len, c.getValueCstr());
      } else {
        ok = ok && appendFmt(st.stage, sizeof(st.stage), st.stage_len, "%ld", (long)c.int_val);
      }

      ok = ok && appendFmt(st.stage, sizeof(st.stage), st.stage_len, "\",\"ps\":\"");
      ok = ok && appendEscapedJson(st.stage, sizeof(st.stage), st.stage_len, c.panel_style);
      ok = ok && appendFmt(st.stage, sizeof(st.stage), st.stage_len, "\",\"es\":\"");
      ok = ok && appendEscapedJson(st.stage, sizeof(st.stage), st.stage_len, c.element_style);
      ok = ok && appendFmt(st.stage, sizeof(st.stage), st.stage_len, "\"}");

      if (locked) Z2S_uiUnlock();

      if (!ok) {
        // Value too big for one piece (> ~1300 B) or the lock wasn't free:
        // send the control without label and value so the JSON stays valid.
        // Styles are static strings (no lock needed) - keep them, so a hidden
        // panel doesn't show up.
        st.stage_len = saved_len;
        bool fb_ok = appendFmt(
          st.stage, sizeof(st.stage), st.stage_len,
          "%s{\"id\":%u,\"t\":%u,\"p\":%u,\"c\":%u,\"e\":%u,\"w\":%u,\"f\":%u,\"r\":%u,\"k\":%u,\"l\":\"\",\"v\":\"\",\"ps\":\"",
          (st.ctrl_idx == 0) ? "" : ",",
          c.id, (uint8_t)c.type, c.parent_id, (uint8_t)c.color,
          c.enabled ? 1 : 0, c.wide_panel ? 1 : 0,
          c.control_flags, c.rows, c.cols);
        fb_ok = fb_ok && appendEscapedJson(st.stage, sizeof(st.stage), st.stage_len, c.panel_style);
        fb_ok = fb_ok && appendFmt(st.stage, sizeof(st.stage), st.stage_len, "\",\"es\":\"");
        fb_ok = fb_ok && appendEscapedJson(st.stage, sizeof(st.stage), st.stage_len, c.element_style);
        fb_ok = fb_ok && appendFmt(st.stage, sizeof(st.stage), st.stage_len, "\"}");
        if (!fb_ok) {
          st.stage_len = saved_len;
          appendFmt(
            st.stage, sizeof(st.stage), st.stage_len,
            "%s{\"id\":%u,\"t\":%u,\"p\":%u,\"c\":%u,\"e\":%u,\"w\":%u,\"f\":%u,\"r\":%u,\"k\":%u,\"l\":\"\",\"v\":\"\",\"ps\":\"\",\"es\":\"\"}",
            (st.ctrl_idx == 0) ? "" : ",",
            c.id, (uint8_t)c.type, c.parent_id, (uint8_t)c.color,
            c.enabled ? 1 : 0, c.wide_panel ? 1 : 0,
            c.control_flags, c.rows, c.cols);
        }
      }
      st.ctrl_idx++;
    } else if (st.ctrl_idx == _control_count) {
      appendFmt(st.stage, sizeof(st.stage), st.stage_len, "]}");
      st.ctrl_idx++;
    }
  }

  return out_off;
}

/*****************************************************************************/

uint16_t Z2S_ESPUIClass::addControl(
  Control::Type type, const char *label, const char *value,
  Control::Color color, uint16_t parent, BasicControl::Callback_t callback,
  void *user_data) {

  if (_control_count >= Z2S_MAX_CONTROLS) {
    log_e("Z2S_MAX_CONTROLS (%u) exceeded!", Z2S_MAX_CONTROLS);
    return 0xFFFF;
  }
  if (!_ensureChunk(_control_count)) return 0xFFFF;

  uint16_t idx = _control_count;
  uint16_t id = idx + 1;

  BasicControl &c = _ctrlAt(idx);
  c.id = id;
  c.parent_id = parent;
  c.type = type;
  c.color = color;
  c.label = label ? label : "";
  c.callback = callback;
  c.user_data = user_data;
  c.enabled = true;
  c.wide_panel = false;
  c.dirty_flags = 0;

  if (type == Control::Type::Number || type == Control::Type::Switcher ||
      type == Control::Type::Select || type == Control::Type::Option) {
    c.int_val = value ? strtol(value, nullptr, 10) : 0;
    c.static_str_val = value;
  } else {
    c.static_str_val = value ? value : "";
  }

  // Only a flash literal may be kept as a pointer. Any other text (a stack
  // buffer, String::c_str()) is gone after the caller returns: copy it.
  if (value && value[0] != '\0' && !z2s_isFlashLiteral(value)) {
    c.static_str_val = "";
    c.setStringValue(value);
  }

  __atomic_store_n(&_control_count, (uint16_t)(idx + 1), __ATOMIC_RELEASE);
  return id;
}

uint16_t Z2S_ESPUIClass::addControl(
  Control::Type type, const char *label, const String &value,
  Control::Color color, uint16_t parent, BasicControl::Callback_t callback,
  void *user_data) {

  uint16_t id = addControl(type, label, "", color, parent, callback, user_data);
  BasicControl *c = getControl(id);
  if (c && c->id != 0xFFFF && value.length() > 0) {
    c->setStringValue(value.c_str());
  }
  return id;
}

uint16_t Z2S_ESPUIClass::addControl(
  Control::Type type, const char *label, long int value,
  Control::Color color, uint16_t parent, BasicControl::Callback_t callback,
  void *user_data) {

  uint16_t id = addControl(type, label, nullptr, color, parent, callback, user_data);
  BasicControl *c = getControl(id);
  if (c && c->id != 0xFFFF) {
    c->setIntValue(value); 
  }
  return id;
}

/*****************************************************************************/

BasicControl *Z2S_ESPUIClass::getControl(uint16_t id) {
  if (id == 0 || id > _control_count) return &_dummy_ctrl;
  return &_ctrlAt(id - 1);
}


/*****************************************************************************/

void Z2S_ESPUIClass::_markDirty(BasicControl *ctrl, uint8_t flag) {
  if (!ctrl || ctrl->id == 0xFFFF) return;
  if (!_ws || _ws->count() == 0) return;
  ctrl->dirty_flags |= flag;
  _has_dirty_controls = true;
}

bool Z2S_ESPUIClass::wsTextAll(const char *payload, size_t len, bool allow_wait) {
  if (!_ws || _ws->count() == 0 || !payload || len == 0) return false;

  // Only loopTask may wait: async_tcp is the task that drains the queues.
  if (allow_wait && _loop_task && xTaskGetCurrentTaskHandle() == _loop_task) {
    uint32_t t0 = millis();
    while (!_ws->availableForWriteAll() && (millis() - t0 < 200)) {
      delay(4);
    }
  }

  if (!_ws->availableForWriteAll()) {
    return false;
  }

  //Z2S_PsramScope psram_scope;
  _ws->textAll(payload, len);
  return true;
}

void Z2S_ESPUIClass::reloadWindows() {
  if (_ws) _ws->closeAll(Z2S_WS_CLOSE_RELOAD, "reload");
}

void Z2S_ESPUIClass::flush(bool allow_wait) {

  if (!_has_dirty_controls) return;

  if (!_ws || _ws->count() == 0) {
    for (uint16_t i = 0; i < _control_count; i++) {
      _ctrlAt(i).dirty_flags = 0;
    }
    _has_dirty_controls = false;
    return;
  }

  char *msg = s_batch_buf;
  constexpr size_t msg_cap = sizeof(s_batch_buf);
  size_t off = 0;
  uint16_t items_in_batch = 0;
  bool any_remaining = false;

  for (uint16_t i = 0; i < _control_count; i++) {
    BasicControl &c = _ctrlAt(i);
    if (c.dirty_flags == 0) continue;

    if (items_in_batch == 0) {
      off = 0;
      appendFmt(msg, msg_cap, off, "{\"type\":\"z2s_batch\",\"u\":[");
    }

    size_t saved_off = off;
    uint8_t flags = c.dirty_flags;

    bool ok = appendFmt(msg, msg_cap, off, "%s{\"id\":%u",
                        (items_in_batch == 0) ? "" : ",", c.id);

    if (ok && (flags & Z2S_DIRTY_VAL)) {
      ok = appendFmt(msg, msg_cap, off, ",\"v\":\"");
      if (c.str_buf || c.static_str_val) {
        ok = ok && appendEscapedJson(msg, msg_cap, off, c.getValueCstr());
      } else {
        ok = ok && appendFmt(msg, msg_cap, off, "%ld", (long)c.int_val);
      }
      ok = ok && appendFmt(msg, msg_cap, off, "\"");
    }

    if (ok && (flags & Z2S_DIRTY_EN)) {
      ok = appendFmt(msg, msg_cap, off, ",\"e\":%u", c.enabled ? 1 : 0);
    }

    if (ok && (flags & Z2S_DIRTY_LBL)) {
      ok = appendFmt(msg, msg_cap, off, ",\"l\":\"") &&
           appendEscapedJson(msg, msg_cap, off, c.label) &&
           appendFmt(msg, msg_cap, off, "\"");
    }

    if (ok && (flags & Z2S_DIRTY_PS)) {
      ok = appendFmt(msg, msg_cap, off, ",\"ps\":\"") &&
           appendEscapedJson(msg, msg_cap, off, c.panel_style) &&
           appendFmt(msg, msg_cap, off, "\"");
    }

    if (ok && (flags & Z2S_DIRTY_ES)) {
      ok = appendFmt(msg, msg_cap, off, ",\"es\":\"") &&
           appendEscapedJson(msg, msg_cap, off, c.element_style) &&
           appendFmt(msg, msg_cap, off, "\"");
    }

    ok = ok && appendFmt(msg, msg_cap, off, "}");

    if (!ok || (msg_cap - off) < 4) {
      off = saved_off;
      if (items_in_batch > 0) {
        appendFmt(msg, msg_cap, off, "]}");
        if (!wsTextAll(msg, off, allow_wait)) {
          any_remaining = true;
          break;
        }
        items_in_batch = 0;
        i--;
        continue;
      } else {
        c.dirty_flags = 0;
        continue;
      }
    }

    c.dirty_flags = 0;
    items_in_batch++;
  }

  if (items_in_batch > 0) {
    appendFmt(msg, msg_cap, off, "]}");
    wsTextAll(msg, off, allow_wait);
  }

  _has_dirty_controls = any_remaining;
}

// Runs on loopTask only. Applies the value carried by the event, then calls
// the control's callback - the same order the browser sent them in.
void Z2S_ESPUIClass::_dispatchControlEvent(const Z2S_WsQueuedEvent &ev) {
  BasicControl *ctrl = getControl(ev.id);
  if (!ctrl || ctrl->id == 0xFFFF) return;

#if Z2S_ESPUI_ENFORCE_ENABLED
  if (!ctrl->enabled && ctrl->type != Control::Type::Tab) {
    log_w("WS event %d for disabled control %u ignored", ev.cb_type, ev.id);
    return;
  }
#endif

  switch (ev.value_op) {
    case Z2S_WS_VAL_INT:
      ctrl->setIntValue(ev.num);
      break;
    case Z2S_WS_VAL_SWITCH:
      ctrl->int_val = ev.num;
      break;
    case Z2S_WS_VAL_TEXT:
      setControlStringLen(ctrl, ev.text ? ev.text : "", ev.text ? ev.text_len : 0);
      break;
    default:
      break;
  }

  if (ctrl->callback) {
    ctrl->callback(ctrl, ev.cb_type, ctrl->user_data);
  }
}

void Z2S_ESPUIClass::loop() {
  // A callback that ends up calling loop() again (e.g. via Z2S_updateWebGUI)
  // must not dispatch further events or flush from inside the callback.
  if (_in_loop) return;
  _in_loop = true;

  if (!_loop_task) _loop_task = xTaskGetCurrentTaskHandle();
  _last_loop_ms = millis();

  Z2S_WsQueuedEvent ev;
  while (dequeueWsEvent(ev)) {
    if (ev.kind == Z2S_WS_EV_CUSTOM) {
      if (_on_ws_custom_cmd) {
        _on_ws_custom_cmd(ev.id);
      }
    } else {
      _dispatchControlEvent(ev);
    }
    if (ev.text) free(ev.text);
    _last_loop_ms = millis();
  }

  if (_restart_requested) {
    _restart_requested = false;
    if (_on_restart_request) _on_restart_request();
  }

  // Tell the pages that showed "busy" that the queue is being processed.
  // _busy_seq is bumped by async_tcp for every "busy on" it sends; comparing
  // sequence numbers avoids losing one sent while this block runs.
  uint32_t busy_seq = _busy_seq;
  if (busy_seq != _busy_acked) {
    static const char busy_off[] = "{\"type\":\"busy\",\"on\":0}";
    if (!_ws || _ws->count() == 0 ||
        wsTextAll(busy_off, sizeof(busy_off) - 1, false)) {
      _busy_acked = busy_seq;
    }
  }

  flush(true);

  _last_loop_ms = millis();
  _in_loop = false;
}

/*****************************************************************************/

void Z2S_ESPUIClass::updateControlValue(uint16_t id, const char *value) {
  
  BasicControl *c = getControl(id);
  if (!c || c->id == 0xFFFF) return;
  
  const char *new_val = value ? value : "";
  
  if ((c->str_buf || c->static_str_val) && 
       strcmp(c->getValueCstr(), new_val) == 0) {
    return;
  }
  c->setStringValue(new_val);
  _markDirty(c, Z2S_DIRTY_VAL);
}

void Z2S_ESPUIClass::updateControlValue(uint16_t id, const String &value) {
  updateControlValue(id, value.c_str());
}

void Z2S_ESPUIClass::updateControlValue(uint16_t id, long int value) {

  BasicControl *c = getControl(id);
  
  if (!c || c->id == 0xFFFF) return;
  
  if (!c->str_buf && !c->static_str_val && c->int_val == value) {
    return;
  }
  c->setIntValue(value);
  _markDirty(c, Z2S_DIRTY_VAL);
}

bool Z2S_ESPUIClass::reserveValue(uint16_t id, uint16_t cap) {
  BasicControl *c = getControl(id);
  if (!c || c->id == 0xFFFF) return false;
  return c->reserve(cap);
}

/*****************************************************************************/

Z2S_GuiStrStats z2s_gui_str_stats;

void Z2S_logGuiStrStats(const char *tag) {
  Z2S_GuiStrStats st;
  {
    Z2S_UiLockGuard ui_lock;
    st = z2s_gui_str_stats;
  }
  log_i("GUI strings [%s]: %u buffers, %u B, allocs %u, grows %u (moved %u), "
        "failed %u, truncated %u, literal refs %u",
        tag ? tag : "", st.buffers, st.bytes, st.allocs, st.grows, st.moves,
        st.failures, st.truncations, st.literal_refs);
  log_i("GUI strings [%s]: internal free %u, largest block %u, min free %u",
        tag ? tag : "",
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
        (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
        (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
}

/*****************************************************************************/

void Z2S_ESPUIClass::updateControlLabel(uint16_t id, const char *label) {
  BasicControl *c = getControl(id);
  if (!c || c->id == 0xFFFF) return;
  const char *new_lbl = label ? label : "";
  if (c->label && strcmp(c->label, new_lbl) == 0) return;
  c->setLabel(new_lbl, false);
  _markDirty(c, Z2S_DIRTY_LBL);
}

void Z2S_ESPUIClass::setEnabled(uint16_t id, bool enable) {
  BasicControl *c = getControl(id);
  if (!c || c->id == 0xFFFF || c->enabled == enable) return;
  c->enabled = enable;
  _markDirty(c, Z2S_DIRTY_EN);
}

void Z2S_ESPUIClass::setPanelStyle(uint16_t id, const char *style) {
  BasicControl *c = getControl(id);
  if (!c || c->id == 0xFFFF) return;
  const char *new_ps = style ? style : "";
  if (c->panel_style && strcmp(c->panel_style, new_ps) == 0) return;
  c->panel_style = new_ps;
  _markDirty(c, Z2S_DIRTY_PS);
}

void Z2S_ESPUIClass::setElementStyle(uint16_t id, const char *style) {
  BasicControl *c = getControl(id);
  if (!c || c->id == 0xFFFF) return;
  const char *new_es = style ? style : "";
  if (c->element_style && strcmp(c->element_style, new_es) == 0) return;
  c->element_style = new_es;
  _markDirty(c, Z2S_DIRTY_ES);
}

void Z2S_ESPUIClass::setPanelWide(uint16_t id, bool wide) {
  BasicControl *c = getControl(id);
  if (c && c->id != 0xFFFF) c->wide_panel = wide;
}

void Z2S_ESPUIClass::setInputType(uint16_t id, const char *input_type) {
  BasicControl *c = getControl(id);
  if (c && c->id != 0xFFFF && input_type && strcmp(input_type, "password") == 0) {
    c->control_flags |= CONTROL_FLAG_PASSWORD;
  }
}

/*****************************************************************************/

void Z2S_ESPUIClass::_handleWsEvent(
  AsyncWebSocket *server, AsyncWebSocketClient *client,
  AwsEventType type, void *arg, uint8_t *data, size_t len) {

  if (type == WS_EVT_CONNECT) {
    // Window limit: close the oldest connected windows (the new one is last).
    // A close frame with our code tells their page not to reconnect.
    uint8_t max_clients = _ws_max_clients_fn ? _ws_max_clients_fn() : 5;
    if (max_clients == 0) max_clients = 1;
    size_t connected = server->count();
    if (connected > max_clients) {
      for (auto &c : server->getClients()) {
        if (connected <= max_clients) break;
        if (&c == client || c.status() != WS_CONNECTED) continue;
        log_i("GUI: %u windows open (max %u), closing the oldest (id %lu)",
              (unsigned)connected, (unsigned)max_clients, (unsigned long)c.id());
        c.close(Z2S_WS_CLOSE_REPLACED, "replaced");
        connected--;
      }
    }
    server->cleanupClients(5);
    // First message on every connection. The page compares the boot id with
    // the one its layout came from and reloads if the gateway has restarted;
    // it sends nothing before this arrives.
    if (client) {
      char hello[48];
      int n = snprintf(hello, sizeof(hello), "{\"type\":\"hello\",\"boot\":\"%08lx\"}",
                       (unsigned long)_boot_id);
      if (n > 0 && (size_t)n < sizeof(hello)) client->text(hello, (size_t)n);
    }
    if (_on_ws_connect) _on_ws_connect();
    return;
  }

  if (type != WS_EVT_DATA || !data || len == 0) return;
  // being closed, e.g. because a password was set: takes no more orders
  if (client && client->status() != WS_CONNECTED) return;

  AwsFrameInfo *info = static_cast<AwsFrameInfo *>(arg);
  if (!info->final || info->index != 0 || info->len != len || info->opcode != WS_TEXT) {
    return;
  }

  const char *raw = reinterpret_cast<const char *>(data);

  // Link check from the page (see wsCheck in the page). Answered here in the
  // network task, so it works while loopTask is busy.
  if (len == 4 && memcmp(raw, "ping", 4) == 0) {
    if (client) client->text("{\"type\":\"pong\"}", 15);
    return;
  }

  const char *colon1 = static_cast<const char *>(memchr(raw, ':', len));
  if (!colon1) return;

  size_t cmd_len = (size_t)(colon1 - raw);
  if (cmd_len == 0 || cmd_len >= 16) return;

  char cmd[16];
  memcpy(cmd, raw, cmd_len);
  cmd[cmd_len] = '\0';

  const char *rest = colon1 + 1;
  size_t rest_len = len - cmd_len - 1;

  if (strcmp(cmd, "uicc") == 0) {
    char id_buf[16];
    size_t copy_n = (rest_len < 15) ? rest_len : 15;
    memcpy(id_buf, rest, copy_n);
    id_buf[copy_n] = '\0';
    Z2S_WsQueuedEvent ev;
    ev.id = (uint16_t)strtoul(id_buf, nullptr, 10);
    ev.kind = Z2S_WS_EV_CUSTOM;
    _queueFromWs(client, ev);
    return;
  }

  const char *colon2 = static_cast<const char *>(memchr(rest, ':', rest_len));
  size_t id_len = colon2 ? (size_t)(colon2 - rest) : rest_len;
  if (id_len == 0 || id_len >= 16) return;

  char id_buf[16];
  memcpy(id_buf, rest, id_len);
  id_buf[id_len] = '\0';

  uint16_t id = (uint16_t)strtoul(id_buf, nullptr, 10);
  // Read-only check: controls are created at build time, before clients connect.
  BasicControl *ctrl = getControl(id);
  if (!ctrl || ctrl->id == 0xFFFF) return;

  const char *val_ptr = colon2 ? (colon2 + 1) : "";
  size_t val_len = colon2 ? (rest_len - id_len - 1) : 0;

  // Parse only. The value travels in the queue entry and is applied to the
  // control in loopTask, right before its callback (see loop()).
  Z2S_WsQueuedEvent ev;
  ev.id = id;
  ev.kind = Z2S_WS_EV_CONTROL;

  if (strcmp(cmd, "bdown") == 0) {
    ev.cb_type = B_DOWN;
  } else if (strcmp(cmd, "bup") == 0) {
    ev.cb_type = B_UP;
  } else if (strcmp(cmd, "sactive") == 0) {
    ev.cb_type = S_ACTIVE;
    ev.value_op = Z2S_WS_VAL_SWITCH;
    ev.num = 1;
  } else if (strcmp(cmd, "sinactive") == 0) {
    ev.cb_type = S_INACTIVE;
    ev.value_op = Z2S_WS_VAL_SWITCH;
    ev.num = 0;
  } else if (strcmp(cmd, "nvalue") == 0 || strcmp(cmd, "slvalue") == 0) {
    char num_buf[24];
    size_t n = (val_len < 23) ? val_len : 23;
    memcpy(num_buf, val_ptr, n);
    num_buf[n] = '\0';
    ev.cb_type = (cmd[0] == 'n') ? N_VALUE : S_VALUE;
    ev.value_op = Z2S_WS_VAL_INT;
    ev.num = strtol(num_buf, nullptr, 10);
  } else if (strcmp(cmd, "tvalue") == 0) {
    ev.cb_type = T_VALUE;
    ev.value_op = Z2S_WS_VAL_TEXT;
    size_t n = (val_len > Z2S_WS_TEXT_MAX) ? Z2S_WS_TEXT_MAX : val_len;
    if (n > 0) {
      ev.text = static_cast<char *>(z2s_gui_malloc(n + 1));
      if (!ev.text) {
        log_e("WS tvalue for control %u: out of memory (%u B)", id, (unsigned)n);
        _sendBusy(client, loopStalledMs(), true);
        return;
      }
      memcpy(ev.text, val_ptr, n);
      ev.text[n] = '\0';
      ev.text_len = (uint16_t)n;
    }
  } else if (strcmp(cmd, "tabvalue") == 0) {
    ev.cb_type = 0;
  } else {
    return;
  }

  _queueFromWs(client, ev);
}

// async_tcp: puts the event in the queue for loopTask. Never runs callbacks.
// If the queue is full the event is dropped and the page is told so; if the
// loop has been quiet for a while the page is told its action is queued.
void Z2S_ESPUIClass::_queueFromWs(AsyncWebSocketClient *client, Z2S_WsQueuedEvent &ev) {
  char *stale_text = nullptr;
  bool queued = enqueueWsEvent(ev, &stale_text);
  if (stale_text) free(stale_text);

  uint32_t stalled_ms = loopStalledMs();

  if (!queued) {
    if (ev.text) {
      free(ev.text);
      ev.text = nullptr;
    }
    log_w("WS event queue full - event %d for id %u dropped (loop quiet for %lu ms)",
          ev.cb_type, ev.id, (unsigned long)stalled_ms);
    _sendBusy(client, stalled_ms, true);
    return;
  }

  if (stalled_ms > Z2S_GUI_BUSY_NOTIFY_MS) {
    _sendBusy(client, stalled_ms, false);
  }
}

void Z2S_ESPUIClass::_sendBusy(AsyncWebSocketClient *client, uint32_t stalled_ms, bool dropped) {
  _busy_seq = _busy_seq + 1;
  if (!client || !client->canSend()) return;
  char msg[80];
  int n = snprintf(msg, sizeof(msg),
                   "{\"type\":\"busy\",\"on\":1,\"ms\":%lu,\"dropped\":%u}",
                   (unsigned long)stalled_ms, dropped ? 1u : 0u);
  if (n > 0 && (size_t)n < sizeof(msg)) client->text(msg, (size_t)n);
}
