#include "Z2S_ESPUI.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "esp_random.h"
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
  uint16_t needed = (len < 32) ? 32 : (len > 2048 ? 2048 : (uint16_t)len);
  if (ctrl->str_buf == nullptr || needed > ctrl->str_cap) {
    ctrl->reserve(needed);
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

#if Z2S_GUI_REQUEST_GUARD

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

// Runs for every request when its headers are complete, before a handler is
// chosen, so a blocked upload never reaches its upload callback. A blocked
// request is sent to Z2S_GUARD_URL. Keep this the last rewrite: the last
// matching rewrite decides the URL.
class Z2S_GuardRewrite : public AsyncWebRewrite {
 public:
  Z2S_GuardRewrite() : AsyncWebRewrite("", Z2S_GUARD_URL) {}

  bool match(AsyncWebServerRequest *request) override {
    if (!ESPUI.requestHostAllowed(request)) {
      guardLog("host", request->host().c_str(), request->url().c_str());
      return true;
    }
    if (guardChecksOrigin(request) && !ESPUI.requestOriginAllowed(request)) {
      guardLog("origin", request->header("Origin").c_str(),
               request->url().c_str());
      return true;
    }
    return false;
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
    if (!ESPUI.requestHostAllowed(request)) {
      sendHostBlockedPage(request);
      return;
    }
    AsyncWebServerResponse *response = request->beginResponse(
      403, "text/plain", "Cross-site request blocked by the Z2S gateway");
    if (!response) return;
    response->addHeader("Connection", "close");
    request->send(response);
  }
};

#endif // Z2S_GUI_REQUEST_GUARD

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

static const char Z2S_INDEX_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Z2S Control Panel</title>
<style>
:root{--bg:#181b20;--card:#252a32;--card-hdr:#1f242b;--text:#f1f5f9;--muted:#cbd5e1;--accent:#3b82f6;--emerald:#10b981;--alizarin:#e74c3c;--border:#374151;--max-w:1020px}
*{box-sizing:border-box}
body{margin:0;font-family:-apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,Helvetica,Arial,sans-serif;background:var(--bg);color:var(--text);font-size:13px;line-height:1.45}
header{background:#111317;border-bottom:1px solid var(--border);padding:10px 16px}
.hdr-inner{max-width:var(--max-w);margin:0 auto;display:flex;justify-content:space-between;align-items:center}
header h1{margin:0;font-size:16px;font-weight:700;letter-spacing:.5px;color:#fff}
#ws-status{font-size:11px;padding:3px 10px;border-radius:12px;font-weight:600;background:#dc2626;color:#fff}
#ws-status.online{background:#16a34a}
.tabs-bar{background:#14171c;border-bottom:1px solid var(--border);padding:10px 16px 0}
.tabs-nav{max-width:var(--max-w);margin:0 auto;display:flex;flex-wrap:wrap;gap:4px}
.tab-btn{background:#1e2229;color:#94a3b8;border:1px solid var(--border);border-bottom:none;padding:8px 13px;font-size:12px;font-weight:600;cursor:pointer;border-radius:6px 6px 0 0;transition:all .15s}
.tab-btn:hover{color:#fff;background:#282d37}
.tab-btn.active{color:#fff;background:var(--card);border-color:var(--accent);border-bottom:2px solid var(--card);margin-bottom:-1px}
.tab-pane{display:none;padding:14px 16px;max-width:var(--max-w);margin:0 auto}
.tab-pane.active{display:flex;flex-wrap:wrap;gap:12px;align-items:flex-start;justify-content:space-between}
.separator{width:100%;border-bottom:1px solid var(--border);padding:8px 4px 4px;margin-top:4px;font-weight:700;font-size:13px;color:#60a5fa;text-transform:uppercase;letter-spacing:.6px}
.panel{background:var(--card);border:1px solid var(--border);border-bottom:3px solid #111317;border-radius:6px;padding:12px 14px;width:calc(50% - 6px);display:flex;flex-wrap:wrap;justify-content:center;align-items:flex-end;align-content:flex-start;gap:0;box-shadow:0 3px 6px rgba(0,0,0,.25);text-align:center;transition:opacity .2s}
.panel.wide{width:100%}
.panel-col{width:calc(50% - 6px);display:flex;flex-direction:column;gap:12px}
.panel-col>.panel{width:100%}
.panel.panel-disabled{opacity:.45;background:#1c2026;border-color:#2d333b;border-bottom-color:#111317;pointer-events:none;filter:grayscale(30%)}
@media(max-width:760px){.panel,.panel-col{width:100%}}
.panel-hdr{width:100%;font-size:13px;font-weight:700;color:#fff;background:rgba(0,0,0,.22);padding:6px 10px;margin:-12px -14px 10px -14px;border-radius:5px 5px 0 0;border-bottom:1px solid var(--border);text-align:center}
.ctrl-wrap{display:inline-flex;flex-direction:column;justify-content:flex-end;align-items:center;width:100%;max-width:100%;margin:0 0 8px 0;vertical-align:bottom;transition:opacity .15s;min-width:0}
.panel:not(.panel-disabled) .ctrl-wrap.ctrl-disabled{opacity:.45;pointer-events:none}
.ctrl-wrap.ctrl-btn-inline{width:auto;flex:0 1 auto;margin:4px}
.ctrl-wrap.ctrl-btn-inline button.z2s-btn{width:auto;min-width:115px;padding:0 14px}
.ctrl-wrap.ctrl-sw-inline{width:205px;flex:0 1 205px;margin:4px 6px}
.ctrl-wrap.ctrl-sw-root{width:auto;flex:0 1 auto;margin:4px auto}
.ctrl-wrap.ctrl-line-break{width:100%!important;height:0!important;min-height:0!important;margin:2px 0!important;padding:0!important;overflow:hidden}
.ctrl-lbl{font-size:11.5px;color:var(--muted);margin-bottom:4px;line-height:1.3;text-align:center;width:100%;max-width:100%;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;cursor:pointer;padding:0 2px;user-select:none}
.ctrl-lbl:hover{color:#fff}
.ctrl-lbl.expanded{white-space:normal;overflow:visible;text-overflow:clip;word-break:break-word}
.ctrl-lbl:not(.expanded) .lbl-br{display:inline}
.ctrl-lbl.expanded .lbl-br{display:block;height:0}
.z2s-label{display:block;width:100%;padding:6px 10px;border-radius:4px;background:rgba(0,0,0,.22);color:var(--text);font-size:12.5px;word-break:break-word;text-align:center}
.z2s-label.z2s-label-clear{background:transparent!important;padding:2px 4px 6px!important;color:var(--muted);font-size:12px}
.z2s-label:empty{display:none}
input[type=text],input[type=password],input[type=number],select,textarea{background:#14171c!important;color:#fff!important;border:1px solid #4b5563!important;border-radius:4px!important;padding:6px 10px!important;font-size:12.5px!important;width:100%!important;height:34px;outline:none!important;margin:0!important}
textarea{height:auto!important;padding:8px 10px!important;font-family:monospace}
input:focus,select:focus,textarea:focus{border-color:var(--accent)!important;box-shadow:0 0 0 2px rgba(59,130,246,.25)!important}
input:disabled,select:disabled,textarea:disabled,button:disabled{opacity:.6;cursor:not-allowed}
button.z2s-btn{background:#3b4252;color:#fff;border:1px solid #4c566a;border-bottom:3px solid #2e3440;border-radius:4px;padding:0 12px;height:34px;width:100%;font-size:12px;font-weight:600;cursor:pointer;transition:all .12s;display:inline-flex;align-items:center;justify-content:center;white-space:nowrap}
button.z2s-btn:hover{background:#434c5e;border-color:#60a5fa}
button.z2s-btn:active{transform:translateY(1px)}
button.z2s-btn.alizarin{background:#c0392b;border-color:#e74c3c;border-bottom-color:#922b21}
button.z2s-btn.alizarin:hover{background:#e74c3c}
button.z2s-btn.emerald{background:#059669;border-color:#10b981;border-bottom-color:#065f46}
button.z2s-btn.emerald:hover{background:#10b981}
.sw-box{display:inline-flex;flex-direction:column;align-items:center;justify-content:center;background:transparent;border:none;padding:2px 4px;width:100%;gap:4px}
.switch{position:relative;display:inline-block;width:46px;height:24px;flex-shrink:0}
.switch input{opacity:0;width:0;height:0}
.slider{position:absolute;cursor:pointer;top:0;left:0;right:0;bottom:0;background:#4b5563;transition:.2s;border-radius:24px;border:1px solid #374151}
.slider:before{position:absolute;content:"";height:18px;width:18px;left:2px;bottom:2px;background:#fff;transition:.2s;border-radius:50%}
input:checked+.slider{background:var(--accent);border-color:#60a5fa}
input:checked+.slider.alizarin{background:var(--alizarin);border-color:#f87171}
input:checked+.slider:before{transform:translateX(22px)}
.z2s-force-hidden{display:none!important}
.subaction-helper-select:disabled{opacity:.5!important;pointer-events:none!important}
#busy-bar{display:none;background:#b45309;color:#fff;font-size:12px;font-weight:600;padding:6px 16px;text-align:center}
#busy-bar.on{display:block}
#busy-bar.dropped{background:#b91c1c}
#busy-restart{display:none;margin-left:10px;background:#7f1d1d;color:#fff;border:1px solid #fca5a5;border-radius:4px;padding:2px 10px;font-size:11px;font-weight:700;cursor:pointer}
#busy-bar.stuck #busy-restart{display:inline-block}
body.z2s-busy main{opacity:.55;pointer-events:none}
</style>
</head>
<body>
<header>
  <div class="hdr-inner">
    <h1 id="ui-title">ZIGBEE ⇄ SUPLA CONTROL PANEL</h1>
    <span id="ws-status">Connecting...</span>
  </div>
</header>
<div id="busy-bar"><span id="busy-text"></span><button id="busy-restart" type="button" onclick="restartGateway()">Restart gateway</button></div>
<div class="tabs-bar"><nav class="tabs-nav" id="tabs-nav"></nav></div>
<main id="tabs-content"></main>
<script src="/z2s_backup.js"></script>
<script>
window.websock=null;
window.__z2sUiReady=false;
window.z2sIrOptions=[];
window.z2sPoOptions=[];
window.z2sTableQueues={};
window.z2sActionEditActive=false;

// Nothing is sent until the gateway's "hello" confirmed that this page's
// layout belongs to the running boot (see handleHello).
window.z2sBootId=null;
window.z2sHelloOk=false;
window.z2sHadHello=false;
function sendWs(msg){
  if(!window.z2sHelloOk)return;
  if(window.websock&&window.websock.readyState===WebSocket.OPEN)window.websock.send(msg);
}
function redirect2ZigbeeOTA(){window.location.assign("/zigbee_ota");}

window.onGatewayCommand=function(cmd,labelId){
  if(cmd==="Z2S_GUI_CMD_START_BACKUP"){
    const el=document.getElementById("id"+labelId)||document.getElementById("l"+labelId);
    if(el)el.innerHTML="Downloading backup...";
    window.Z2SBackup.backupPartitions(window.Z2SBackup.PARTITIONS,(name,pct)=>{
      if(el)el.innerHTML=`Downloading ${name}... ${pct}%`;
    }).then(r=>{
      if(el)el.innerHTML=r.ok?"Backup complete!":"Backup failed: "+r.failed.join(", ");
    });
  }else if(cmd==="Z2S_GUI_CMD_UI_LOCKDOWN"){
    document.body.style.pointerEvents="none";
    document.body.style.opacity="0.5";
  }else if(cmd==="CMD_UI_UNLOCK"){
    document.body.style.pointerEvents="auto";
    document.body.style.opacity="1";
  }
};

window.buttonclick=function(id,isdown){
  const btn=document.getElementById("btn"+id);
  if(btn&&btn.disabled)return;
  const txt=btn?btn.textContent.trim():"";
  if(txt==="Gateway Update Center"){
    if(!isdown)window.location.assign("/update");
    return;
  }
  if(txt==="Upload Zigbee OTA file"){
    if(!isdown)redirect2ZigbeeOTA();
    return;
  }
  sendWs((isdown?"bdown:":"bup:")+id);
};

window.numberchange=function(id){
  const el=document.getElementById("num"+id)||document.getElementById("text"+id);
  if(el)sendWs("nvalue:"+id+":"+el.value);
};

function activateTab(tabId){
  document.querySelectorAll(".tab-btn").forEach(b=>b.classList.toggle("active",b.dataset.tab==tabId));
  document.querySelectorAll(".tab-pane").forEach(p=>p.classList.toggle("active",p.id==="tab"+tabId));
  sendWs("tabvalue:"+tabId);
}

function setCtrlLabelHtml(lblEl,rawHtml){
  if(!lblEl)return;
  lblEl.innerHTML=String(rawHtml??"").replace(/<br\s*\/?>/gi,'<span class="lbl-br"> </span>');
  lblEl.title=(lblEl.textContent||"").trim();
}

function syncLabelVisibility(wrap,el){
  if(!wrap||!el||Number(wrap.dataset.ctrlType)!==2)return;
  const isEmpty=!el.innerHTML||el.innerHTML.trim()==="";
  const isRoot=wrap.dataset.isRoot==="1";
  const isClear=el.classList.contains("z2s-label-clear");
  if(isEmpty&&isRoot){
    wrap.style.display="none";
  }else if(isEmpty&&isClear){
    wrap.classList.add("ctrl-line-break");
    wrap.style.display="";
  }else{
    wrap.classList.remove("ctrl-line-break");
    if(wrap.dataset.psHidden!=="1")wrap.style.display="";
  }
}

function applyCleanStyles(wrap,el,esStr,psStr,enabled,isRootPanel,ctrlType,parentPanel){
  const targetPanel=parentPanel||(isRootPanel?wrap.parentElement:null);
  const canDisableWholePanel=isRootPanel&&ctrlType===2;

  if(enabled!==undefined){
    wrap.classList.toggle("ctrl-disabled",!enabled);
    if(el)el.disabled=!enabled;
    if(canDisableWholePanel&&targetPanel)targetPanel.classList.toggle("panel-disabled",!enabled);
  }
  if(psStr!==undefined&&psStr!==null){
    if(psStr.includes("display: none")){
      wrap.dataset.psHidden="1";
      wrap.style.display="none";
      if(isRootPanel&&targetPanel)targetPanel.style.display="none";
    }else if(psStr.includes("#bbb")){
      wrap.dataset.psHidden="0";
      wrap.classList.add("ctrl-disabled");
      if(canDisableWholePanel&&targetPanel)targetPanel.classList.add("panel-disabled");
    }else if(psStr.length>0){
      wrap.dataset.psHidden="0";
      if(el&&!el.disabled)wrap.classList.remove("ctrl-disabled");
      if(canDisableWholePanel&&targetPanel&&(!el||!el.disabled))targetPanel.classList.remove("panel-disabled");
    }
  }
  if(esStr!==undefined&&esStr!==null){
    const hasW=esStr.includes("width:");
    if(esStr.length>0){
      if(ctrlType===2){
        if(esStr.includes("background-color: unset")||esStr.includes("background-color: transparent")){
          if(el)el.classList.add("z2s-label-clear");
        }
        if(el){
          el.style.cssText=esStr;
          el.style.width="100%";
          el.style.minWidth="0";
          el.style.margin="0";
          el.style.opacity="1";
        }
        wrap.style.cssText+=";"+esStr;
      }else{
        wrap.style.cssText+=";"+esStr;
        if(el&&esStr.includes("resize:"))el.style.resize="none";
      }
    }
    if(ctrlType===3){
      wrap.classList.toggle("ctrl-btn-inline",!hasW);
    }else if(ctrlType===4){
      if(isRootPanel&&!hasW)wrap.classList.add("ctrl-sw-root");
      else wrap.classList.toggle("ctrl-sw-inline",!hasW);
    }
  }
  if(ctrlType===2)syncLabelVisibility(wrap,el);
}

function createControlDom(c,isRootPanel,parentPanel){
  const wrap=document.createElement("div");
  wrap.className="ctrl-wrap";
  wrap.id="wrap"+c.id;
  wrap.dataset.isRoot=isRootPanel?"1":"0";
  wrap.dataset.ctrlType=c.t;

  if(!isRootPanel&&c.l&&c.t!==3&&c.t!==4){
    const lbl=document.createElement("div");
    lbl.className="ctrl-lbl";
    lbl.id="lbl"+c.id;
    setCtrlLabelHtml(lbl,c.l);
    lbl.onclick=()=>lbl.classList.toggle("expanded");
    wrap.appendChild(lbl);
  }
  let el=null;
  if(c.t===2){
    el=document.createElement("div");
    el.className="z2s-label";
    el.id="id"+c.id;
    el.innerHTML=c.v??"";
    const lAlias=document.createElement("span");
    lAlias.id="l"+c.id;
    lAlias.style.display="none";
    wrap.appendChild(lAlias);
  }else if(c.t===3){
    el=document.createElement("button");
    el.type="button";
    el.className="z2s-btn"+(c.c===6?" alizarin":(c.c===1?" emerald":""));
    el.id="btn"+c.id;
    el.innerHTML=c.v||c.l||"Button";
    el.onmousedown=()=>window.buttonclick(c.id,true);
    el.onmouseup=()=>window.buttonclick(c.id,false);
  }else if(c.t===4){
    const swBox=document.createElement("div");
    swBox.className="sw-box";
    if(!isRootPanel&&c.l){
      const st=document.createElement("div");
      st.className="ctrl-lbl";
      st.style.marginBottom="2px";
      st.id="lbl"+c.id;
      setCtrlLabelHtml(st,c.l);
      st.onclick=(e)=>{e.stopPropagation();st.classList.toggle("expanded");};
      swBox.appendChild(st);
    }
    const sw=document.createElement("label");
    sw.className="switch";
    el=document.createElement("input");
    el.type="checkbox";
    el.id="s"+c.id;
    el.checked=Number(c.v)>0;
    el.onchange=()=>sendWs((el.checked?"sactive:":"sinactive:")+c.id);
    const sp=document.createElement("span");
    sp.className="slider"+(c.c===6?" alizarin":"");
    sw.appendChild(el);
    sw.appendChild(sp);
    swBox.appendChild(sw);
    wrap.appendChild(swBox);
  }else if(c.t===5){
    el=document.createElement("input");
    el.type="number";
    el.id="num"+c.id;
    el.value=c.v??0;
    el.onchange=()=>window.numberchange(c.id);
  }else if(c.t===6){
    if(c.f&1){
      el=document.createElement("textarea");
      el.rows=c.r||3;
      el.cols=c.k||48;
    }else{
      el=document.createElement("input");
      el.type=(c.f&2)?"password":"text";
    }
    el.id="text"+c.id;
    el.value=c.v??"";
    el.onchange=()=>sendWs("tvalue:"+c.id+":"+el.value);
  }else if(c.t===7){
    el=document.createElement("select");
    el.id="select"+c.id;
    el.dataset.initVal=String(c.v??-1);
    el.onchange=()=>{
      el.dataset.initVal=String(el.value);
      updateActionThresholdsVisibility();
      syncSubactionDropdown();
      sendWs("slvalue:"+c.id+":"+el.value);
    };
  }
  if(el&&c.t!==4)wrap.appendChild(el);
  applyCleanStyles(wrap,el,c.es||"",c.ps||"",Boolean(c.e),isRootPanel,c.t,parentPanel);
  return wrap;
}

function updateSelectOptions(targetSelects,optionsData,selectedValue=null,clearExisting=true){
  const targets=Array.isArray(targetSelects)?targetSelects:[targetSelects];
  let optionsList=[];
  if(Array.isArray(optionsData)){
    optionsList=optionsData.map(item=>Array.isArray(item)
      ?{value:item[0],label:item[1],selected:Boolean(item[2])}
      :{value:item.value??item.val??item.id,label:item.label??item.name??item.text,selected:Boolean(item.selected??item.isSelected)}
    );
  }else if(typeof optionsData==="object"&&optionsData!==null){
    optionsList=Object.entries(optionsData).map(([value,label])=>({value,label,selected:false}));
  }
  const targetSelectedStr=(selectedValue!==null&&selectedValue!==undefined)?String(selectedValue):null;
  targets.forEach(target=>{
    const selectEl=(typeof target==="string")
      ?(document.getElementById(target)||document.querySelector(`select[name="${target}"]`)||document.querySelector(target))
      :(target instanceof HTMLElement?target:null);
    if(!selectEl)return;
    if(clearExisting){
      selectEl.innerHTML="";
      if(targetSelectedStr!==null)selectEl.dataset.initVal=targetSelectedStr;
    }
    const desiredVal=targetSelectedStr!==null?targetSelectedStr:(selectEl.dataset.initVal??null);
    const fragment=document.createDocumentFragment();
    optionsList.forEach(({value,label,selected})=>{
      const opt=document.createElement("option");
      opt.value=value;
      opt.textContent=label;
      if(desiredVal!==null&&String(value)===desiredVal)opt.selected=true;
      else if(selected)opt.selected=true;
      fragment.appendChild(opt);
    });
    selectEl.appendChild(fragment);
    if(desiredVal!==null&&Array.from(selectEl.options).some(o=>String(o.value)===desiredVal)){
      selectEl.value=desiredVal;
    }
  });
  updateActionThresholdsVisibility();
  syncSubactionDropdown();
}

function sendActionClickToESP32(actionIndex){
  const hiddenInput=document.getElementById("num2");
  if(hiddenInput){hiddenInput.value=actionIndex;window.numberchange(2);}
}

function formatActionTableCell(cellContent,colIdx,isIr,isPo){
  const str=String(cellContent);
  if(isIr||isPo)return str;
  if(colIdx===0){
    const lower=str.toLowerCase();
    if(lower.endsWith(" (on)"))return `<span class="action-name-cell"><span class="action-btn-on">ON</span><span class="action-name-text">${str.slice(0,-5)}</span></span>`;
    if(lower.endsWith(" (off)"))return `<span class="action-name-cell"><span class="action-btn-off">OFF</span><span class="action-name-text">${str.slice(0,-6)}</span></span>`;
    return `<span class="action-name-cell"><span class="action-name-text">${str}</span></span>`;
  }
  if(colIdx===1||colIdx===3){
    let metaIdx=str.indexOf(" (v:");
    if(metaIdx===-1)metaIdx=str.indexOf(" (sid:");
    if(metaIdx!==-1&&str.endsWith(")"))return `<span class="action-flat-btn">${str.slice(0,metaIdx)}</span><span class="action-btn-meta">${str.slice(metaIdx)}</span>`;
    return `<span class="action-flat-btn">${str}</span>`;
  }
  if(colIdx===2||colIdx===4){
    const safe=str.split('"').join("\x26quot;");
    return `<span class="channel-cell-wrap"><span class="channel-chain-btn" data-channel="${safe}" title="Filter actions linked to this channel">🔗</span><span class="channel-cell-name">${str}</span></span>`;
  }
  return str;
}

function filterActionTable(targetId){
  const targetLabel=document.getElementById(targetId);
  if(!targetLabel)return;
  const searchInput=targetLabel.querySelector(".table-search-input");
  const clearBtn=targetLabel.querySelector(".table-search-clear");
  const countBadge=targetLabel.querySelector(".table-search-count");
  const tbody=targetLabel.querySelector("tbody");
  if(!searchInput||!tbody)return;
  const query=searchInput.value.trim().toLowerCase();
  targetLabel.dataset.searchQuery=searchInput.value;
  if(clearBtn)clearBtn.style.display=query.length>0?"inline-flex":"none";
  const isIr=targetLabel.dataset.isIr==="1";
  const isPo=targetLabel.dataset.isPo==="1";
  const colSpan=(isIr||isPo)?3:5;
  const searchCols=(isIr||isPo)?[1]:[0,2,4];
  const rows=tbody.querySelectorAll("tr[data-action-idx]");
  let visibleCount=0;
  rows.forEach(row=>{
    const cells=row.querySelectorAll("td");
    let rowMatches=!query;
    searchCols.forEach(colIdx=>{
      const cell=cells[colIdx];
      if(!cell)return;
      let rawText=cell.getAttribute("title")||cell.textContent||"";
      if(!isIr&&!isPo&&colIdx===0){
        const lr=rawText.toLowerCase();
        if(lr.endsWith(" (on)"))rawText=rawText.slice(0,-5);
        else if(lr.endsWith(" (off)"))rawText=rawText.slice(0,-6);
      }
      const colHit=Boolean(query)&&rawText.toLowerCase().includes(query);
      if(colHit)rowMatches=true;
      if(!isIr&&!isPo&&(colIdx===2||colIdx===4)){
        const wrap=cell.querySelector(".channel-cell-wrap");
        if(wrap){
          wrap.classList.toggle("chain-match-src",colHit&&colIdx===2);
          wrap.classList.toggle("chain-match-dst",colHit&&colIdx===4);
        }
      }
    });
    row.style.display=rowMatches?"":"none";
    if(rowMatches)visibleCount++;
  });
  let noMatchRow=tbody.querySelector("tr.no-search-match");
  if(rows.length>0&&visibleCount===0){
    if(!noMatchRow){
      noMatchRow=document.createElement("tr");
      noMatchRow.className="no-search-match";
      noMatchRow.innerHTML=`<td colspan="${colSpan}" style="text-align:center;padding:16px;color:#94a3b8;font-style:italic;">No matching items found</td>`;
      tbody.appendChild(noMatchRow);
    }
    noMatchRow.style.display="";
  }else if(noMatchRow){
    noMatchRow.style.display="none";
  }
  if(countBadge)countBadge.textContent=query?`${visibleCount} / ${rows.length}`:`${rows.length}`;
}

function updateActionTable(data){
  if(!data||!data.target)return;
  const targetLabel=document.getElementById(data.target);
  if(targetLabel)renderActionTableImmediate(targetLabel,data);
}

function renderActionTableImmediate(targetLabel,data){
  const isIr=Boolean(data.is_ir);
  const isPo=Boolean(data.is_po);
  const colSpan=(isIr||isPo)?3:5;
  const emptyMsg=isIr?"No IR codes saved for this device":(isPo?"No Pushover messages available":"No actions available");
  const searchPlaceholder=isIr?"Search IR command by name...":(isPo?"Search Pushover message by name...":"Search by action, source, or destination channel...");
  targetLabel.dataset.isIr=isIr?"1":"0";
  targetLabel.dataset.isPo=isPo?"1":"0";
  const savedSearch=targetLabel.dataset.searchQuery||"";
  const isExpanded=targetLabel.dataset.isExpanded==="1";
  let rowsHtml="";
  if(!data.d||data.d.length===0){
    rowsHtml=`<tr><td colspan="${colSpan}" style="text-align:center;padding:16px;color:#94a3b8;font-style:italic;">${emptyMsg}</td></tr>`;
  }else{
    if(!data.append){
      if(isIr)window.z2sIrOptions=[];
      if(isPo)window.z2sPoOptions=[];
    }
    data.d.forEach((row,index)=>{
      if((isIr||isPo)&&row.length>=2){
        const slotId=parseInt(String(row[0]).replace("#",""),10);
        if(!isNaN(slotId)){
          const entry={id:slotId,label:`${row[0]} - ${row[1]}`};
          if(isIr)window.z2sIrOptions.push(entry);
          if(isPo)window.z2sPoOptions.push(entry);
        }
      }
      const absoluteIndex=(data.start_idx!==undefined?data.start_idx:0)+index;
      const style=(absoluteIndex===data.s)?"background-color:rgba(59,130,246,0.28);font-weight:bold;":"font-weight:normal;";
      rowsHtml+=`<tr style="${style}" data-action-idx="${absoluteIndex}">`;
      row.forEach((cell,colIdx)=>{
        const cleanCell=String(cell).split('"').join("\x26quot;");
        rowsHtml+=`<td style="padding:4px 6px;border-bottom:1px solid rgba(255,255,255,0.08);vertical-align:middle;" title="${cleanCell}">${formatActionTableCell(cell,colIdx,isIr,isPo)}</td>`;
      });
      rowsHtml+="</tr>";
    });
  }
  if(data.append){
    const tbody=targetLabel.querySelector("tbody");
    if(tbody){tbody.insertAdjacentHTML("beforeend",rowsHtml);filterActionTable(data.target);}
    return;
  }
  const T=`#${data.target}`;
  let html=`<style>`+
    `${T} tbody tr[data-action-idx]{cursor:pointer;transition:background .15s}`+
    `${T} tbody tr[data-action-idx]:hover{background-color:rgba(59,130,246,.22)!important}`+
    `${T} th{position:sticky;top:0;background:#1e2229;color:#e2e8f0;font-weight:600;border-bottom:2px solid #475569;z-index:10}`+
    `${T} th,${T} td{overflow:hidden;text-overflow:ellipsis;white-space:nowrap}`+
    `${T} td{font-size:11px}`+
    `${T} .table-search-bar{display:flex;align-items:center;gap:8px;margin-top:4px;padding:5px 10px;background:rgba(0,0,0,.25);border:1px solid rgba(128,128,128,.25);border-bottom:none;border-radius:6px 6px 0 0}`+
    `${T} .table-search-input{flex:1;background:rgba(255,255,255,.08)!important;border:1px solid rgba(255,255,255,.2)!important;border-radius:4px!important;color:#f8fafc!important;padding:4px 8px!important;font-size:12px!important;outline:none!important;margin:0!important;height:26px!important}`+
    `${T} .table-search-clear,${T} .table-expand-btn{display:inline-flex;align-items:center;justify-content:center;background:rgba(255,255,255,.12);border:1px solid rgba(255,255,255,.2);color:#cbd5e1;border-radius:4px;height:24px;font-size:11px;font-weight:600;cursor:pointer;user-select:none;flex-shrink:0}`+
    `${T} .table-search-clear{display:none;padding:0 7px}`+
    `${T} .table-expand-btn{width:24px;font-size:12px}`+
    `${T} .table-search-count{font-size:11px;font-weight:600;color:#94a3b8;min-width:36px;text-align:right}`+
    `${T} .action-name-cell{display:inline-flex;align-items:center;gap:6px;font-size:11px;max-width:100%}`+
    `${T} .action-name-text,${T} .channel-cell-name{font-size:11px;overflow:hidden;text-overflow:ellipsis}`+
    `${T} .action-btn-on,${T} .action-btn-off{display:inline-flex;align-items:center;justify-content:center;padding:2px 6px;font-size:10px;font-weight:700;border-radius:4px;flex-shrink:0}`+
    `${T} .action-btn-on{background:#2ecc71;color:#fff;border:1px solid #27ae60}`+
    `${T} .action-btn-off{background:#e74c3c;color:#fff;border:1px solid #c0392b}`+
    `${T} .action-flat-btn{display:inline-block;padding:1px 6px;font-size:11px;font-weight:600;border-radius:4px;background:rgba(255,255,255,.08);border:1px solid rgba(255,255,255,.18);color:inherit}`+
    `${T} .action-btn-meta{font-size:11px;opacity:.8;margin-left:3px}`+
    `${T} .channel-cell-wrap{display:inline-flex;align-items:center;gap:5px;padding:1px 5px;border-radius:4px;max-width:100%}`+
    `${T} .channel-chain-btn{display:inline-flex;align-items:center;justify-content:center;font-size:10px;padding:1px 4px;border-radius:3px;background:rgba(255,255,255,.1);border:1px solid rgba(255,255,255,.2);cursor:pointer;opacity:.75;flex-shrink:0}`+
    `${T} .chain-match-src{background:rgba(59,130,246,.22);border:1px solid rgba(96,165,250,.55);color:#93c5fd;font-weight:600}`+
    `${T} .chain-match-dst{background:rgba(245,158,11,.22);border:1px solid rgba(251,191,36,.55);color:#fcd34d;font-weight:600}`+
    `${T} div[tabindex]{height:210px;overflow:auto;overscroll-behavior:contain;border:1px solid rgba(128,128,128,.25);transition:height .25s ease}`+
    `${T} div[tabindex].table-fullscreen{height:70vh!important}`+
    `${T} .table-footer-hints{display:flex;flex-wrap:wrap;gap:14px;justify-content:center;align-items:center;background:rgba(0,0,0,.3);border:1px solid rgba(255,255,255,.15);border-top:none;border-radius:0 0 6px 6px;padding:5px 10px;font-size:10px;color:#cbd5e1}`+
    `${T} .table-footer-hints kbd{background:#334155;border:1px solid #475569;border-radius:3px;color:#f8fafc;font-size:9px;font-weight:600;padding:2px 4px}`+
    `${T} .table-disabled{pointer-events:none!important;overflow-y:hidden!important;opacity:.5!important;filter:grayscale(50%)}`+
    `${T} .table-status-badge{display:inline-block;padding:2px 8px;border-radius:12px;font-size:.7rem;font-weight:600;text-transform:uppercase}`+
    `${T} .badge-active{background:#065f46;color:#d1fae5;border:1px solid #10b981}`+
    `${T} .badge-locked{background:#7f1d1d;color:#fee2e2;border:1px solid #ef4444}`+
  `</style>`;
  const headerHtml=isIr
    ?"<th style='padding:5px 6px;width:80px;'>ID (sid)</th><th style='padding:5px 6px;width:220px;'>Command Name</th><th style='padding:5px 6px;width:420px;'>IR Code (Base64)</th>"
    :isPo
    ?"<th style='padding:5px 6px;width:80px;'>ID (sid)</th><th style='padding:5px 6px;width:220px;'>Message Name</th><th style='padding:5px 6px;width:420px;'>Message Text</th>"
    :"<th style='padding:5px 6px;width:135px;'>Name (state)</th><th style='padding:5px 6px;width:135px;'>Supla event</th><th style='padding:5px 6px;width:180px;'>Source channel</th><th style='padding:5px 6px;width:120px;'>Supla action</th><th style='padding:5px 6px;width:180px;'>Destination channel</th>";
  const safeSavedSearch=savedSearch.split('"').join("\x26quot;");
  html+=`<div class="table-search-bar">`+
    `<input type="text" class="table-search-input" placeholder="\uD83D\uDD0D ${searchPlaceholder}" value="${safeSavedSearch}" autocomplete="off">`+
    `<span class="table-search-clear" title="Clear search">✕</span>`+
    `<span class="table-search-count">0</span>`+
    `<span class="table-expand-btn" title="Toggle table height">${isExpanded?"⤡":"⤢"}</span>`+
  `</div>`+
  `<div tabindex="0" class="${isExpanded?"table-fullscreen":""}">`+
    `<table style="width:100%;min-width:750px;table-layout:fixed;border-collapse:collapse;text-align:left;">`+
      `<thead><tr>${headerHtml}</tr></thead><tbody>${rowsHtml}</tbody>`+
    `</table>`+
  `</div>`+
  `<div class="table-footer-hints">`+
    `<span><span class="table-status-badge badge-active">Active</span></span>`+
    `<span><kbd>↑</kbd><kbd>↓</kbd> Navigate</span>`+
    `<span><kbd>PgUp</kbd><kbd>PgDn</kbd> ±5 Rows</span>`+
    `<span><kbd>Home</kbd><kbd>End</kbd> First/Last</span>`+
  `</div>`;
  targetLabel.innerHTML=html;
  targetLabel.style.display="block";
  if(targetLabel.parentElement){
    targetLabel.parentElement.classList.remove("ctrl-line-break");
    targetLabel.parentElement.style.display="";
  }
  const searchInput=targetLabel.querySelector(".table-search-input");
  const clearBtn=targetLabel.querySelector(".table-search-clear");
  const expandBtn=targetLabel.querySelector(".table-expand-btn");
  const container=targetLabel.querySelector("div[tabindex='0']");
  const tbody=targetLabel.querySelector("tbody");
  if(searchInput){
    searchInput.addEventListener("input",()=>filterActionTable(data.target));
    searchInput.addEventListener("keydown",(e)=>{
      if(e.key==="Escape"){searchInput.value="";filterActionTable(data.target);}
      else if(e.key==="ArrowDown"&&container){e.preventDefault();container.focus();}
    });
  }
  if(clearBtn&&searchInput){
    clearBtn.addEventListener("click",()=>{searchInput.value="";filterActionTable(data.target);searchInput.focus();});
  }
  if(expandBtn&&container){
    expandBtn.addEventListener("click",()=>{
      const isFull=container.classList.toggle("table-fullscreen");
      targetLabel.dataset.isExpanded=isFull?"1":"0";
      expandBtn.innerHTML=isFull?"⤡":"⤢";
    });
  }
  filterActionTable(data.target);
  if(tbody&&container){
    const activateRow=(rowElement,shouldScroll=true)=>{
      if(!rowElement)return;
      const actionIndex=parseInt(rowElement.getAttribute("data-action-idx"),10);
      if(isNaN(actionIndex))return;
      highlightActionRow({target:data.target,s:actionIndex},shouldScroll);
      const clickMask=isIr?0x4000:(isPo?0x2000:0);
      sendActionClickToESP32(actionIndex|clickMask);
    };
    tbody.addEventListener("click",function(e){
      const chainBtn=e.target.closest(".channel-chain-btn");
      if(chainBtn&&searchInput){
        e.stopPropagation();
        const chName=chainBtn.getAttribute("data-channel")||"";
        searchInput.value=(searchInput.value.trim().toLowerCase()===chName.trim().toLowerCase())?"":chName;
        filterActionTable(data.target);
        return;
      }
      const clickedRow=e.target.closest("tr[data-action-idx]");
      if(!clickedRow)return;
      container.focus();
      activateRow(clickedRow,false);
    });
    container.addEventListener("keydown",function(e){
      const navKeys=["ArrowUp","ArrowDown","Home","End","PageUp","PageDown","Enter"," "];
      if(!navKeys.includes(e.key))return;
      const visibleRows=Array.from(tbody.querySelectorAll("tr[data-action-idx]")).filter(r=>r.style.display!=="none");
      if(!visibleRows.length)return;
      let currentIndex=visibleRows.findIndex(r=>r.style.fontWeight==="bold");
      if(currentIndex===-1)currentIndex=0;
      if(e.key==="Enter"||e.key===" "){e.preventDefault();visibleRows[currentIndex].click();return;}
      let nextIndex=currentIndex;
      if(e.key==="ArrowUp")nextIndex=Math.max(0,currentIndex-1);
      else if(e.key==="ArrowDown")nextIndex=Math.min(visibleRows.length-1,currentIndex+1);
      else if(e.key==="PageUp")nextIndex=Math.max(0,currentIndex-5);
      else if(e.key==="PageDown")nextIndex=Math.min(visibleRows.length-1,currentIndex+5);
      else if(e.key==="Home")nextIndex=0;
      else if(e.key==="End")nextIndex=visibleRows.length-1;
      if(nextIndex!==currentIndex){e.preventDefault();activateRow(visibleRows[nextIndex],true);}
    });
  }
}

window.setTableDisabled=function(targetId,isDisabled){
  const targetLabel=document.getElementById(targetId);
  if(!targetLabel)return;
  if(targetLabel.dataset.isIr!=="1"&&targetLabel.dataset.isPo!=="1")window.z2sActionEditActive=Boolean(isDisabled);
  const container=targetLabel.querySelector("div[tabindex]");
  const searchBar=targetLabel.querySelector(".table-search-bar");
  const searchInput=targetLabel.querySelector(".table-search-input");
  const badge=targetLabel.querySelector(".table-status-badge");
  if(isDisabled){
    if(container){container.classList.add("table-disabled");container.setAttribute("tabindex","-1");container.blur();}
    if(searchBar)searchBar.classList.add("table-disabled");
    if(searchInput)searchInput.disabled=true;
    if(badge){badge.textContent="Locked";badge.className="table-status-badge badge-locked";}
  }else{
    if(container){container.classList.remove("table-disabled");container.setAttribute("tabindex","0");}
    if(searchBar)searchBar.classList.remove("table-disabled");
    if(searchInput)searchInput.disabled=false;
    if(badge){badge.textContent="Active";badge.className="table-status-badge badge-active";}
  }
  setTimeout(()=>{updateActionThresholdsVisibility();syncSubactionDropdown();},50);
};

function highlightActionRow(data,shouldScroll=true){
  const targetLabel=document.getElementById(data.target);
  if(!targetLabel)return;
  targetLabel.querySelectorAll("tbody tr[data-action-idx]").forEach(row=>{
    const rowIdx=parseInt(row.getAttribute("data-action-idx"),10);
    if(rowIdx===data.s){
      row.style.backgroundColor="rgba(59, 130, 246, 0.28)";
      row.style.fontWeight="bold";
      if(shouldScroll&&row.style.display!=="none")row.scrollIntoView({behavior:"smooth",block:"nearest"});
    }else{
      row.style.backgroundColor="";
      row.style.fontWeight="normal";
    }
  });
}

function editActionRow(data){
  const targetLabel=document.getElementById(data.target);
  if(!targetLabel)return;
  const isIr=targetLabel.dataset.isIr==="1";
  const isPo=targetLabel.dataset.isPo==="1";
  const targetRow=targetLabel.querySelector(`tbody tr[data-action-idx="${data.idx}"]`)||
                  targetLabel.querySelectorAll("tbody tr[data-action-idx]")[data.idx];
  if(targetRow&&Array.isArray(data.d)){
    const cells=targetRow.querySelectorAll("td");
    data.d.forEach((newCellContent,i)=>{
      if(cells[i]){
        cells[i].innerHTML=formatActionTableCell(newCellContent,i,isIr,isPo);
        cells[i].title=String(newCellContent);
      }
    });
    if((isIr||isPo)&&data.d.length>=2){
      const slotId=parseInt(String(data.d[0]).replace("#",""),10);
      const newLabel=`${data.d[0]} - ${data.d[1]}`;
      const targetList=isIr?window.z2sIrOptions:window.z2sPoOptions;
      if(targetList&&!isNaN(slotId)){
        const item=targetList.find(opt=>opt.id===slotId);
        if(item)item.label=newLabel;
        else targetList.push({id:slotId,label:newLabel});
        syncSubactionDropdown();
      }
    }
    filterActionTable(data.target);
  }
}

function updateActionThresholdsVisibility(){
  let eventSelect=null;
  for(const sel of document.querySelectorAll("select")){
    if(sel.options.length>0&&sel.options[0].text.includes("Select source event")){eventSelect=sel;break;}
  }
  if(!eventSelect)return;
  const panel=eventSelect.closest(".panel")||eventSelect.parentElement.parentElement;
  if(!panel)return;
  let thresh1Wrap=null,thresh2Wrap=null;
  panel.querySelectorAll("input[type='text']").forEach(inp=>{
    const wrap=inp.parentElement;
    if(!wrap)return;
    const lt=wrap.textContent.toLowerCase();
    if(lt.includes("main threshold"))thresh1Wrap=wrap;
    else if(lt.includes("secondary threshold"))thresh2Wrap=wrap;
  });
  if(!thresh1Wrap||!thresh2Wrap)return;
  const val=parseInt(eventSelect.value,10);
  const selectedText=eventSelect.options[eventSelect.selectedIndex]?eventSelect.options[eventSelect.selectedIndex].text.toLowerCase():"";
  const isCondition=!isNaN(val)&&val>=0xFFFF;
  thresh1Wrap.style.display=isCondition?"":"none";
  thresh2Wrap.style.display=(isCondition&&selectedText.includes("between"))?"":"none";
}

function syncSubactionDropdown(){
  let subInput=null;
  document.querySelectorAll("input").forEach(inp=>{
    const wrap=inp.parentElement;
    if(wrap&&wrap.textContent.includes("Subaction ID"))subInput=inp;
  });
  if(!subInput)return;
  let actionSelect=null;
  for(const sel of document.querySelectorAll("select")){
    if(sel.options.length>0&&sel.options[0].text.includes("Select destination action")){actionSelect=sel;break;}
  }
  if(!actionSelect)return;
  const isFormDisabled=!window.z2sActionEditActive||subInput.disabled||actionSelect.disabled;
  const selectedActionText=(!isFormDisabled&&actionSelect.selectedIndex>=0&&actionSelect.options[actionSelect.selectedIndex])
    ?actionSelect.options[actionSelect.selectedIndex].text.toUpperCase():"";
  const isIrMode=selectedActionText.includes("SEND IR CODE");
  const isPoMode=selectedActionText.includes("SEND PUSHOVER MESSAGE");
  let helperSelect=subInput.parentElement.querySelector(".subaction-helper-select");
  if(!helperSelect){
    helperSelect=document.createElement("select");
    helperSelect.className="subaction-helper-select z2s-force-hidden";
    subInput.insertAdjacentElement("afterend",helperSelect);
    helperSelect.addEventListener("change",function(){
      subInput.value=this.value;
      const numId=subInput.id.replace("num","").replace("text","");
      if(numId)window.numberchange(numId);
    });
  }
  if(isFormDisabled||(!isIrMode&&!isPoMode)){
    helperSelect.value="0";
    helperSelect.disabled=true;
    helperSelect.classList.add("z2s-force-hidden");
    subInput.classList.remove("z2s-force-hidden");
    return;
  }
  const optionsData=isIrMode?(window.z2sIrOptions||[]):(window.z2sPoOptions||[]);
  const placeholder=isIrMode?"Select IR code (sid)...":"Select Pushover message (sid)...";
  const currentVal=String(subInput.value||"0");
  let html=`<option value="0">${placeholder}</option>`;
  if(optionsData.length===0){
    html+=`<option value="${currentVal}" selected>No saved items (sid: ${currentVal})</option>`;
  }else{
    optionsData.forEach(opt=>{
      const selected=String(opt.id)===currentVal?" selected":"";
      html+=`<option value="${opt.id}"${selected}>${opt.label.split('"').join("\x26quot;")}</option>`;
    });
  }
  helperSelect.innerHTML=html;
  helperSelect.disabled=false;
  subInput.classList.add("z2s-force-hidden");
  helperSelect.classList.remove("z2s-force-hidden");
}

function applySingleControlUpdate(u){
  const id=u.id;
  if(id===undefined||id<0)return;
  const wrap=document.getElementById("wrap"+id);
  const el=document.getElementById("id"+id)||
           document.getElementById("text"+id)||
           document.getElementById("num"+id)||
           document.getElementById("select"+id)||
           document.getElementById("s"+id)||
           document.getElementById("btn"+id);
  const val=(u.v!==undefined)?u.v:(u.op==="val"?u.value:undefined);
  if(val!==undefined&&el){
    if(el.type==="checkbox")el.checked=Number(val)>0;
    else if(el.tagName==="DIV"||el.tagName==="BUTTON"){
      el.innerHTML=val;
      if(el.tagName==="DIV")syncLabelVisibility(wrap,el);
    }else if(el.tagName==="SELECT"){
      el.dataset.initVal=String(val);
      el.value=String(val);
    }else el.value=val;
  }
  const en=(u.e!==undefined)?Boolean(u.e):(u.op==="en"?Boolean(u.enabled):undefined);
  if(en!==undefined){
    if(el)el.disabled=!en;
    if(wrap){
      wrap.classList.toggle("ctrl-disabled",!en);
      if(wrap.dataset.isRoot==="1"&&Number(wrap.dataset.ctrlType)===2&&wrap.parentElement){
        wrap.parentElement.classList.toggle("panel-disabled",!en);
      }
    }
  }
  const lblVal=(u.l!==undefined)?u.l:(u.op==="lbl"?u.label:undefined);
  if(lblVal!==undefined){
    const lbl=document.getElementById("lbl"+id);
    if(lbl)setCtrlLabelHtml(lbl,lblVal);
    else{
      const hdr=document.getElementById("hdr"+id);
      if(hdr)hdr.innerHTML=lblVal;
    }
  }
  const psVal=(u.ps!==undefined)?u.ps:(u.op==="ps"?u.style:undefined);
  if(psVal!==undefined&&wrap){
    applyCleanStyles(wrap,el,undefined,psVal,undefined,wrap.dataset.isRoot==="1",Number(wrap.dataset.ctrlType||0),wrap.parentElement);
  }
  const esVal=(u.es!==undefined)?u.es:(u.op==="es"?u.style:undefined);
  if(esVal!==undefined&&wrap){
    applyCleanStyles(wrap,el,esVal,undefined,undefined,wrap.dataset.isRoot==="1",Number(wrap.dataset.ctrlType||0),wrap.parentElement);
  }
}

async function loadUiLayout(){
  const res=await fetch("/api/ui");
  const data=await res.json();
  window.z2sBootId=data.boot||null;
  if(data.title)document.getElementById("ui-title").textContent=data.title;
  const nav=document.getElementById("tabs-nav");
  const main=document.getElementById("tabs-content");
  nav.innerHTML="";
  main.innerHTML="";
  const panels={};
  const tabs=[];
  data.controls.forEach(c=>{
    if(c.t===0){
      const btn=document.createElement("button");
      btn.className="tab-btn"+(tabs.length===0?" active":"");
      btn.dataset.tab=c.id;
      btn.innerHTML=c.v||c.l||("Tab "+c.id);
      btn.onclick=()=>activateTab(c.id);
      nav.appendChild(btn);
      const pane=document.createElement("div");
      pane.className="tab-pane"+(tabs.length===0?" active":"");
      pane.id="tab"+c.id;
      main.appendChild(pane);
      tabs.push(c.id);
    }
  });
  data.controls.forEach(c=>{
    if(c.t===0)return;
    if(c.t===8){
      const sel=document.getElementById("select"+c.p);
      if(sel){
        const opt=document.createElement("option");
        opt.value=c.v;
        opt.textContent=c.l;
        if(String(c.v)===sel.dataset.initVal)opt.selected=true;
        sel.appendChild(opt);
      }
      return;
    }
    const parentTab=document.getElementById("tab"+c.p);
    if(c.t===1){
      if(parentTab){
        const sep=document.createElement("div");
        sep.className="separator";
        sep.innerHTML=c.l||c.v||"";
        parentTab.appendChild(sep);
      }
      return;
    }
    if(parentTab||c.p===65535){
      const targetTab=parentTab||main.firstElementChild;
      if(!targetTab)return;
      const panel=document.createElement("div");
      panel.className="panel"+(c.w?" wide":"");
      panel.id="panel"+c.id;
      if(c.ps&&c.ps.includes("display: none"))panel.style.display="none";
      if(c.l){
        const hdr=document.createElement("div");
        hdr.className="panel-hdr";
        hdr.id="hdr"+c.id;
        hdr.innerHTML=c.l;
        panel.appendChild(hdr);
      }
      panel.appendChild(createControlDom(c,true,panel));
      const prevEl=targetTab.lastElementChild;
      if(!c.w&&prevEl&&(c.l==="Installation code"||(c.ps&&c.ps.includes("stack-prev")))){
        if(prevEl.classList.contains("panel")&&!prevEl.classList.contains("wide")){
          const col=document.createElement("div");
          col.className="panel-col";
          targetTab.replaceChild(col,prevEl);
          col.appendChild(prevEl);
          col.appendChild(panel);
        }else if(prevEl.classList.contains("panel-col")){
          prevEl.appendChild(panel);
        }else{
          targetTab.appendChild(panel);
        }
      }else{
        targetTab.appendChild(panel);
      }
      panels[c.id]=panel;
    }else if(panels[c.p]){
      panels[c.p].appendChild(createControlDom(c,false,panels[c.p]));
    }
  });
  window.__z2sUiReady=true;
  connectWebSocket();
}

// "Busy" state: the gateway queued our action but its main loop is busy
// (pairing, a Zigbee query, Supla reconnect...). Any message other than
// "busy" comes from the main loop, so it also ends the busy state.
window.z2sBusy={on:false,since:0,dropped:false,restarting:false,timer:null};
function setBusy(on,ms,dropped){
  const b=window.z2sBusy;
  if(on){
    const since=Date.now()-(Number(ms)||0);
    if(!b.on||since<b.since)b.since=since;
    b.on=true;
    if(dropped)b.dropped=true;
    if(!b.timer)b.timer=setInterval(renderBusy,1000);
  }else{
    b.on=false;
    b.dropped=false;
    b.restarting=false;
    if(b.timer){clearInterval(b.timer);b.timer=null;}
  }
  renderBusy();
}
function renderBusy(){
  const b=window.z2sBusy,bar=document.getElementById("busy-bar");
  if(!bar)return;
  bar.classList.toggle("on",b.on);
  bar.classList.toggle("dropped",b.on&&b.dropped);
  document.body.classList.toggle("z2s-busy",b.on);
  if(!b.on)return;
  const s=Math.max(0,Math.round((Date.now()-b.since)/1000));
  if(b.restarting){document.getElementById("busy-text").textContent="Restarting gateway... "+s+" s";bar.classList.remove("stuck");return;}
  document.getElementById("busy-text").textContent=(b.dropped
    ?"Gateway busy - an action could NOT be queued, repeat it when this bar disappears. "
    :"Gateway busy - your action is queued and will run shortly. ")+s+" s";
  bar.classList.toggle("stuck",s>=30);
}
function restartGateway(){
  const s=Math.round((Date.now()-window.z2sBusy.since)/1000);
  if(!confirm("The gateway has not processed GUI actions for "+s+" s.\n\n"+
    "Restart it now? This is a hard reset: changes not saved yet may be lost."))return;
  window.z2sBusy.restarting=true;
  renderBusy();
  fetch("/restart?force=1",{method:"POST"}).catch(()=>{});
}

// The gateway restarted since this page was built: control ids may now belong
// to different controls, so rebuild the page. sessionStorage limits this to
// 3 reloads a minute in case the ids never match.
function reloadForNewBoot(){
  window.z2sHelloOk=false;
  let n=0;
  try{
    const r=JSON.parse(sessionStorage.getItem("z2sReload")||"{}");
    n=(Date.now()-(r.t||0)<60000)?(r.n||0):0;
    sessionStorage.setItem("z2sReload",JSON.stringify({n:n+1,t:Date.now()}));
  }catch(e){}
  const badge=document.getElementById("ws-status");
  if(n>=3){
    setBusy(false);
    badge.textContent="Gateway restarted - reload this page";
    badge.className="";
    return;
  }
  badge.textContent="Gateway restarted - reloading...";
  setTimeout(()=>location.reload(),Math.floor(Math.random()*1000));
}
// Same boot, connection was only interrupted: values may have changed while
// we were away, so take them again from /api/ui (to this page only).
async function refreshValues(){
  try{
    const res=await fetch("/api/ui",{cache:"no-store"});
    const data=await res.json();
    if(data.boot&&window.z2sBootId&&data.boot!==window.z2sBootId){reloadForNewBoot();return;}
    const focused=document.activeElement;
    (data.controls||[]).forEach(c=>{
      if(c.t===0)return;
      const u={id:c.id,l:c.l,e:c.e,ps:c.ps,es:c.es};
      const el=document.getElementById("text"+c.id)||document.getElementById("num"+c.id);
      if(!(el&&el===focused))u.v=c.v;  // don't overwrite a field being edited
      applySingleControlUpdate(u);
    });
  }catch(e){console.warn("Z2S value refresh failed",e);}
}
function handleHello(boot){
  if(window.z2sBootId&&boot&&boot!==window.z2sBootId){reloadForNewBoot();return;}
  try{sessionStorage.removeItem("z2sReload");}catch(e){}
  const reconnect=window.z2sHadHello;
  window.z2sHadHello=true;
  window.z2sHelloOk=true;
  setBusy(false);
  if(!window.__z2sUiReady)return;
  if(reconnect)refreshValues();
  setTimeout(()=>sendWs("uicc:1"),200);
}

// WebSocket link. A gateway that restarts or loses power closes nothing, so
// a browser can keep a dead socket "open" for minutes (phones: until the
// page is reloaded). So:
//  - on a planned restart the gateway sends {"type":"restart"} first;
//  - when nothing has arrived for a while the visible page sends "ping",
//    which the gateway answers from its network task (a busy main loop
//    still answers), and reconnects if no answer comes;
//  - when the page comes back on screen it checks the link at once.
const Z2S_PING_IDLE_MS=10000;  // quiet this long -> ping
const Z2S_PONG_MS=8000;        // no answer this long -> reconnect
const Z2S_PROBE_MS=4000;       // same, when the page comes back on screen
const Z2S_CONNECT_MS=5000;     // a connect attempt may take this long
window.z2sWs={gen:0,lastRx:0,pingAt:0,pingWait:Z2S_PONG_MS,connectAt:0,retry:null,fails:0};

function wsScheduleConnect(ms){
  const s=window.z2sWs;
  if(s.retry)clearTimeout(s.retry);
  s.retry=setTimeout(()=>{s.retry=null;connectWebSocket();},ms);
}
// Abandon the current socket (its late events are ignored) and connect again.
function wsDrop(reason,retryMs){
  const s=window.z2sWs,ws=window.websock;
  s.gen++;
  s.pingAt=0;
  window.z2sHelloOk=false;
  if(ws){
    ws.onopen=ws.onmessage=ws.onclose=ws.onerror=null;
    try{ws.close();}catch(e){}
  }
  window.websock=null;
  const badge=document.getElementById("ws-status");
  if(badge&&!window.z2sBusy.restarting){badge.textContent="Reconnecting...";badge.className="";}
  console.info("Z2S link: "+reason);
  s.fails++;
  wsScheduleConnect(retryMs!==undefined?retryMs:(s.fails>10?5000:2000));
}
function wsPing(waitMs){
  const s=window.z2sWs,ws=window.websock;
  if(!ws||ws.readyState!==WebSocket.OPEN)return;
  try{ws.send("ping");}catch(e){wsDrop("send failed",0);return;}
  if(!s.pingAt){s.pingAt=Date.now();s.pingWait=waitMs;}
}
function wsCheck(){
  const s=window.z2sWs,ws=window.websock,now=Date.now();
  if(!ws)return;
  if(ws.readyState===WebSocket.CONNECTING){
    if(now-s.connectAt>Z2S_CONNECT_MS)wsDrop("connect timeout",0);
    return;
  }
  if(ws.readyState!==WebSocket.OPEN)return;  // closing: onclose follows
  if(s.pingAt&&now-s.pingAt>s.pingWait){wsDrop("no answer from gateway");return;}
  // Hidden pages don't ping (battery, gateway load); wsProbe checks the
  // link when the page is shown again.
  if(!s.pingAt&&document.visibilityState!=="hidden"&&now-s.lastRx>=Z2S_PING_IDLE_MS)
    wsPing(Z2S_PONG_MS);
}
// Page shown again (screen on, tab switched back, network back).
function wsProbe(){
  if(document.visibilityState==="hidden"||!window.__z2sUiReady)return;
  const s=window.z2sWs,ws=window.websock;
  if(!ws){if(!s.retry)wsScheduleConnect(0);return;}
  if(ws.readyState===WebSocket.OPEN){
    if(Date.now()-s.lastRx<2000)return;     // just heard from the gateway
    if(s.pingAt&&Date.now()-s.pingAt>Z2S_PROBE_MS){wsDrop("no answer from gateway",0);return;}
    if(!s.pingAt)wsPing(Z2S_PROBE_MS);
    setTimeout(wsCheck,Z2S_PROBE_MS+100);
  }
  wsCheck();
}
setInterval(wsCheck,2000);
document.addEventListener("visibilitychange",wsProbe);
window.addEventListener("pageshow",wsProbe);
window.addEventListener("online",wsProbe);
window.addEventListener("focus",wsProbe);

// The gateway is about to restart: wait for it, then hello reloads the page.
function wsGatewayRestarting(){
  setBusy(true,0,false);
  window.z2sBusy.restarting=true;
  renderBusy();
  const badge=document.getElementById("ws-status");
  if(badge){badge.textContent="Gateway restarting...";badge.className="";}
  window.z2sWs.fails=0;
  wsDrop("gateway restart",3000);
}

function connectWebSocket(){
  const s=window.z2sWs;
  if(s.retry){clearTimeout(s.retry);s.retry=null;}
  const old=window.websock;
  if(old){
    old.onopen=old.onmessage=old.onclose=old.onerror=null;
    try{old.close();}catch(e){}
  }
  const proto=location.protocol==="https:"?"wss://":"ws://";
  const gen=++s.gen;
  const ws=new WebSocket(proto+location.host+"/ws");
  window.websock=ws;
  s.connectAt=Date.now();
  s.pingAt=0;
  const badge=document.getElementById("ws-status");
  ws.onopen=()=>{
    if(gen!==s.gen)return;
    s.lastRx=Date.now();
    if(!window.z2sBusy.restarting){badge.textContent="Connected";badge.className="online";}
    window.z2sHelloOk=false;  // wait for the gateway's hello (handleHello)
  };
  ws.onmessage=(evt)=>{
    if(gen!==s.gen)return;
    s.lastRx=Date.now();
    s.pingAt=0;               // any message proves the link
    try{
      const msg=JSON.parse(evt.data);
      if(!msg||typeof msg!=="object")return;
      if(msg.type==="pong")return;
      if(msg.type==="hello"){
        s.fails=0;
        badge.textContent="Connected";badge.className="online";
        handleHello(msg.boot);return;
      }
      if(msg.type==="restart"){wsGatewayRestarting();return;}
      if(!window.z2sHelloOk)return;
      if(msg.type==="busy"){setBusy(Boolean(msg.on),msg.ms,Boolean(msg.dropped));return;}
      if(window.z2sBusy.on)setBusy(false);
      if(msg.type==="z2s_batch"&&Array.isArray(msg.u))msg.u.forEach(applySingleControlUpdate);
      else if(msg.type==="z2s_upd")applySingleControlUpdate(msg);
      else if(msg.type==="update_select")updateSelectOptions(msg.targets||msg.target,msg.options,msg.selected,msg.clear??true);
      else if(msg.type==="update_action_table")updateActionTable(msg);
      else if(msg.type==="highlight_action_row")highlightActionRow(msg);
      else if(msg.type==="edit_action_row")editActionRow(msg);
      else if(msg.type==="EXEC_JS"){try{(0,eval)(msg.code);}catch(err){console.error(err);}}
      if(window.z2sActionEditActive){updateActionThresholdsVisibility();syncSubactionDropdown();}
    }catch(e){console.error("WS parse error:",e);}
  };
  ws.onclose=()=>{
    if(gen!==s.gen)return;
    wsDrop("connection closed");
  };
}

window.addEventListener("beforeunload",()=>{
  if(window.websock&&window.websock.readyState===WebSocket.OPEN)window.websock.close();
});
function startUi(){
  loadUiLayout().catch(e=>{
    console.warn("Z2S layout load failed",e);
    const badge=document.getElementById("ws-status");
    if(badge)badge.textContent="Loading layout failed - retrying...";
    setTimeout(startUi,3000);
  });
}
window.addEventListener("DOMContentLoaded",startUi);
</script>
</body>
</html>)rawliteral";

/*****************************************************************************/

#if Z2S_USE_PSRAM
bool Z2S_ESPUIClass::_ensureControlsAllocated() {
  if (_controls) return true;
  void *raw = z2s_gui_malloc(sizeof(BasicControl) * Z2S_MAX_CONTROLS);
  if (!raw) {
    log_e("Failed to allocate _controls pool!");
    return false;
  }
  _controls = static_cast<BasicControl *>(raw);
  for (uint16_t i = 0; i < Z2S_MAX_CONTROLS; i++) {
    new (&_controls[i]) BasicControl();
  }
  return true;
}
#endif

/*****************************************************************************/

void Z2S_ESPUIClass::begin(
  const char *title, const char *username, const char *password, uint16_t port) {

  //Z2S_PsramScope psram_scope;
#if Z2S_USE_PSRAM
  _ensureControlsAllocated();
#endif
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

#if Z2S_GUI_REQUEST_GUARD
    // First handler, so no other route can claim the guard's URL.
    _server->addHandler(new Z2S_GuardRejectHandler());
    _server->addRewrite(new Z2S_GuardRewrite());
#endif

    _ws = new AsyncWebSocket("/ws");

    _ws->onEvent([this](AsyncWebSocket *server, AsyncWebSocketClient *client,
                        AwsEventType type, void *arg, uint8_t *data, size_t len) {
      this->_handleWsEvent(server, client, type, arg, data, len);
    });

    _server->addHandler(_ws);

    _server->on("/", HTTP_GET, [](AsyncWebServerRequest *request) {
      AsyncWebServerResponse *response =
        request->beginResponse_P(200, "text/html", Z2S_INDEX_HTML);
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
  log_i("Z2S_ESPUI started with %u controls (sizeof(_controls) = %u B)",
        _control_count, (unsigned)sizeof(_controls));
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
      appendFmt(st.stage, sizeof(st.stage), st.stage_len, "\",\"boot\":\"%08lx\",\"controls\":[",
                (unsigned long)_boot_id);
    }

    if (st.ctrl_idx < _control_count) {
      const BasicControl &c = _controls[st.ctrl_idx];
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

      if (c.str_buf || c.static_str_val) {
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

#if Z2S_USE_PSRAM
  if (!_ensureControlsAllocated()) return 0xFFFF;
#endif
  if (_control_count >= Z2S_MAX_CONTROLS) {
    log_e("Z2S_MAX_CONTROLS (%u) exceeded!", Z2S_MAX_CONTROLS);
    return 0xFFFF;
  }

  uint16_t idx = _control_count++;
  uint16_t id = idx + 1;

  BasicControl &c = _controls[idx];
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
#if Z2S_USE_PSRAM
  if (!_controls) return &_dummy_ctrl;
#endif
  if (id == 0 || id > _control_count) return &_dummy_ctrl;
  return &_controls[id - 1];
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

void Z2S_ESPUIClass::flush(bool allow_wait) {

  if (!_has_dirty_controls) return;

  if (!_ws || _ws->count() == 0) {
    for (uint16_t i = 0; i < _control_count; i++) {
      _controls[i].dirty_flags = 0;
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
    BasicControl &c = _controls[i];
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
