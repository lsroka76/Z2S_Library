#ifndef Z2S_ESPUI_H_
#define Z2S_ESPUI_H_

#include <Arduino.h>
#include <ESPAsyncWebServer.h>
#include <Z2S_log.h>

#if defined(CONFIG_IDF_TARGET_ESP32S3) && (defined(BOARD_HAS_PSRAM) || defined(CONFIG_SPIRAM))
  #define Z2S_USE_PSRAM 1
  #include "esp_heap_caps.h"
  #include "esp_attr.h"
#else
  #define Z2S_USE_PSRAM 0
#endif

static inline void *z2s_gui_malloc(size_t size) {
#if Z2S_USE_PSRAM
  void *p = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (p) return p;
#endif
  return malloc(size);
}

static inline void *z2s_gui_calloc(size_t count, size_t size) {
#if Z2S_USE_PSRAM
  void *p = heap_caps_calloc(count, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (p) return p;
#endif
  return calloc(count, size);
}

// Zero-filled block that lives until the end of the scope: PSRAM on S3
// (internal heap if PSRAM is exhausted), internal heap on C6.
//
// Use this instead of "EXT_RAM_BSS_ATTR static ...": EXT_RAM_BSS_ATTR is
// empty in the Arduino core (CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY is
// not set), so such buffers end up in internal RAM for good.
template <typename T>
class Z2S_PsramBlock {
 public:
  Z2S_PsramBlock() : _p(static_cast<T *>(z2s_gui_calloc(1, sizeof(T)))) {
    if (!_p) log_e("Z2S_PsramBlock: out of memory (%u B)", (unsigned)sizeof(T));
  }
  ~Z2S_PsramBlock() { free(_p); }
  Z2S_PsramBlock(const Z2S_PsramBlock &) = delete;
  Z2S_PsramBlock &operator=(const Z2S_PsramBlock &) = delete;
  T *get() const { return _p; }

 private:
  T *_p;
};

static inline void *z2s_gui_realloc(void *ptr, size_t size) {
#if Z2S_USE_PSRAM
  void *p = heap_caps_realloc(ptr, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (p) return p;
#endif
  return realloc(ptr, size);
}

// Scoped RAII guard: routes AsyncWebServer/AsyncWebSocket allocations to PSRAM on S3, no-op on C6
struct Z2S_PsramScope {
#if Z2S_USE_PSRAM
  Z2S_PsramScope()  { heap_caps_malloc_extmem_enable(0); }
  ~Z2S_PsramScope() {
    #ifdef CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL
      heap_caps_malloc_extmem_enable(CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL);
    #else
      heap_caps_malloc_extmem_enable(4096);
    #endif
  }
#else
  Z2S_PsramScope()  {}
  ~Z2S_PsramScope() {}
#endif
};

// Maximum number of UI controls + static options across all tabs.
// Controls are allocated in chunks of Z2S_CONTROLS_CHUNK as addControl()
// needs them (PSRAM on S3, internal heap on C6), so this cap only sizes the
// chunk pointer table (4 B per chunk); unused capacity costs no RAM.
#ifndef Z2S_CONTROLS_CHUNK
#define Z2S_CONTROLS_CHUNK 32
#endif
#ifndef Z2S_MAX_CONTROLS
#define Z2S_MAX_CONTROLS 640
#endif
#define Z2S_CONTROLS_CHUNKS \
  ((Z2S_MAX_CONTROLS + Z2S_CONTROLS_CHUNK - 1) / Z2S_CONTROLS_CHUNK)

// Callback event types matching ESPUI
#define B_DOWN     -1
#define B_UP        1
#define S_ACTIVE    2
#define S_INACTIVE -2
#define SL_VALUE    3
#define N_VALUE     4
#define T_VALUE     5
#define S_VALUE     6

// A browser event that arrives while loopTask hasn't run ESPUI.loop() for
// this long gets a {"type":"busy"} reply, so the page can show that the
// action is queued. Events are never executed outside loopTask.
#ifndef Z2S_GUI_BUSY_NOTIFY_MS
#define Z2S_GUI_BUSY_NOTIFY_MS 1000
#endif

// POST /restart without force=1 restarts gracefully (via the loopTask
// callback) only if ESPUI.loop() ran within this window.
#ifndef Z2S_GUI_RESTART_GRACEFUL_MS
#define Z2S_GUI_RESTART_GRACEFUL_MS 2000
#endif

// Request guard. Every HTTP request and WebSocket handshake is checked when
// its headers arrive, before any handler or upload callback runs:
//  - Host must be an IP address, localhost, a *.local name or one of the
//    names given to setHostNames(). Stops DNS rebinding: a malicious site
//    pointing its own name at the gateway's IP to read the GUI and its
//    settings through the visitor's browser.
//  - Origin, when present on a non-GET request or a WebSocket handshake,
//    must match Host (or the extra name). Stops other sites from sending
//    commands, uploads, firmware or a restart through the visitor's browser.
// Rejected requests get 403. Set to 0 to turn both checks off.
// The same place asks for the login (z2s_auth.h) once a gateway password is
// set: 401, with the login page if the browser asked for a page. The login
// check doesn't depend on this switch.
#ifndef Z2S_GUI_REQUEST_GUARD
#define Z2S_GUI_REQUEST_GUARD 1
#endif

// On a software restart, open pages are told {"type":"restart"} and the
// restart waits this long so the message leaves before Wi-Fi stops.
#ifndef Z2S_GUI_RESTART_NOTIFY_MS
#define Z2S_GUI_RESTART_NOTIFY_MS 150
#endif

// Ignore browser events for controls that are disabled on the server.
#ifndef Z2S_ESPUI_ENFORCE_ENABLED
#define Z2S_ESPUI_ENFORCE_ENABLED 1
#endif

// Max text value accepted from the browser (matches setControlStringLen cap)
#define Z2S_WS_TEXT_MAX 2048

// Max total text held by queued browser events (heap). Beyond it events are
// dropped and the page is told so. C6 has no PSRAM, so keep it small there.
#ifndef Z2S_WS_TEXT_BUDGET
#if Z2S_USE_PSRAM
#define Z2S_WS_TEXT_BUDGET 32768
#else
#define Z2S_WS_TEXT_BUDGET 8192
#endif
#endif

// Control flags matching custom ESPUI extensions
#define CONTROL_FLAG_TEXTAREA 0x01
#define CONTROL_FLAG_PASSWORD 0x02

// Dirty flags for coalesced WebSocket batching
#define Z2S_DIRTY_VAL 0x01
#define Z2S_DIRTY_EN  0x02
#define Z2S_DIRTY_LBL 0x04
#define Z2S_DIRTY_PS  0x08
#define Z2S_DIRTY_ES  0x10

namespace Control {
  using ControlId_t = uint16_t;
  static constexpr uint16_t noParent = 0xFFFF;

  enum class Type : uint8_t {
    Tab = 0,
    Separator,
    Label,
    Button,
    Switcher,
    Number,
    Text,
    Select,
    Option
  };

  enum class Color : uint8_t {
    Turquoise = 0,
    Emerald,
    Peterriver,
    Wetasphalt,
    Sunflower,
    Carrot,
    Alizarin,
    Dark,
    None
  };
}


// Lock for control buffers (str_buf, heap labels). loopTask holds it inside
// the BasicControl setters that move or rewrite a buffer; async_tcp holds it
// while copying one control into a GET /api/ui response. It is recursive and
// uses priority inheritance. Never hold it across slow work.
// Controls may only be changed from loopTask: from other tasks (Zigbee
// callbacks, Gemini tasks...) post an addGUICommand() instead.
void Z2S_uiLock();
void Z2S_uiUnlock();
bool Z2S_uiTryLock(uint32_t timeout_ms);

struct Z2S_UiLockGuard {
  Z2S_UiLockGuard() { Z2S_uiLock(); }
  ~Z2S_UiLockGuard() { Z2S_uiUnlock(); }
  Z2S_UiLockGuard(const Z2S_UiLockGuard &) = delete;
  Z2S_UiLockGuard &operator=(const Z2S_UiLockGuard &) = delete;
};

// Statistics of the control string buffers (str_buf). Changed only under
// Z2S_uiLock. Z2S_logGuiStrStats() prints them with the heap state.
struct Z2S_GuiStrStats {
  uint32_t buffers = 0;       // str_buf blocks held now
  uint32_t bytes = 0;         // bytes held in them (capacity + 1 each)
  uint32_t allocs = 0;        // first allocations of a str_buf
  uint32_t grows = 0;         // reallocs of an existing str_buf
  uint32_t moves = 0;         // ... that moved the block (left a hole)
  uint32_t failures = 0;      // allocations that failed
  uint32_t truncations = 0;   // values cut to fit after a failed grow
  uint32_t literal_refs = 0;  // values kept as a pointer to a flash literal
};
extern Z2S_GuiStrStats z2s_gui_str_stats;
void Z2S_logGuiStrStats(const char *tag);

// True if p points into the application's flash .rodata (string literals,
// const tables). Such text stays valid for the whole run, so a control can
// keep the pointer instead of a heap copy. Uses the linker's own bounds:
// esp_ptr_in_drom() is not used because on S3 the same address window also
// maps PSRAM.
extern "C" char _rodata_start[];
extern "C" char _rodata_end[];
static inline bool z2s_isFlashLiteral(const char *p) {
  return p && p >= _rodata_start && p < _rodata_end;
}

// Capacity used when a str_buf has to grow: the block (capacity + 1) is a
// power of two from 32 B to 4 KB, so a label goes through few sizes and the
// holes it leaves fit other labels. Above 4 KB the exact length is used.
static inline uint16_t z2s_strClassCap(size_t len) {
  size_t block = 32;
  while (block < len + 1 && block < 4096) block <<= 1;
  if (block < len + 1) block = len + 1;
  if (block > 65535) block = 65535;
  return static_cast<uint16_t>(block - 1);
}

class BasicControl {
public:
  using Callback_t = void (*)(BasicControl *sender, int type, void *param);

  uint16_t id = 0xFFFF;
  uint16_t parent_id = Control::noParent;
  uint16_t str_cap = 0; // Packed here to save 4 bytes per BasicControl
  Control::Type type = Control::Type::Label;
  Control::Color color = Control::Color::Dark;

  uint8_t control_flags = 0;
  uint8_t dirty_flags = 0;
  uint8_t rows = 1;
  uint8_t cols = 32;
  bool enabled : 1;
  bool wide_panel : 1;
  bool label_is_heap : 1;

  const char *label = "";
  const char *panel_style = "";
  const char *element_style = "";

  Callback_t callback = nullptr;
  void *user_data = nullptr;

  int32_t int_val = 0;
  char *str_buf = nullptr;
  const char *static_str_val = nullptr;

  BasicControl() : enabled(true), wide_panel(false), label_is_heap(false) {}

  uint16_t GetId() const { return id; }

  void setUserData(void *data) { user_data = data; }
  void *getUserData() const { return user_data; }

  // Makes room for cap characters (plus the NUL). Never shrinks. Used
  // directly for an exact size, e.g. a large info label reserved once while
  // the GUI is built; setStringValue() grows in size classes instead.
  // Returns false if the allocation failed (the old buffer is kept).
  bool reserve(uint16_t cap) {
    if (cap == 0) return str_buf != nullptr;
    Z2S_UiLockGuard ui_lock;
    if (cap <= str_cap && str_buf != nullptr) return true;

    char *old_buf = str_buf;
    uint16_t old_cap = str_buf ? str_cap : 0;
    char *new_buf = static_cast<char *>(z2s_gui_realloc(str_buf, cap + 1));
    if (!new_buf) {
      z2s_gui_str_stats.failures++;
      return false;
    }
    if (old_buf == nullptr) {
      if (static_str_val) {
        strncpy(new_buf, static_str_val, cap);
        new_buf[cap] = '\0';
      } else {
        new_buf[0] = '\0';
      }
      z2s_gui_str_stats.allocs++;
      z2s_gui_str_stats.buffers++;
      z2s_gui_str_stats.bytes += cap + 1;
    } else {
      z2s_gui_str_stats.grows++;
      if (new_buf != old_buf) z2s_gui_str_stats.moves++;
      z2s_gui_str_stats.bytes += cap - old_cap;
    }
    str_buf = new_buf;
    str_cap = cap;
    return true;
  }

  void setStringValue(const char *val) {
    if (!val) val = "";
    Z2S_UiLockGuard ui_lock;
    size_t len = strlen(val);

    if (str_buf == nullptr) {
      // No buffer yet: an empty value or a flash literal needs no copy.
      if (len == 0) {
        static_str_val = "";
        int_val = 0;
        return;
      }
      if (z2s_isFlashLiteral(val)) {
        static_str_val = val;
        int_val = strtol(val, nullptr, 10);
        z2s_gui_str_stats.literal_refs++;
        return;
      }
    }

    if (str_buf == nullptr || len > str_cap) {
      reserve(z2s_strClassCap(len));
    }
    if (str_buf) {
      if (len > str_cap) {
        // The grow failed: keep the old buffer and cut the text to fit.
        len = str_cap;
        z2s_gui_str_stats.truncations++;
      }
      memcpy(str_buf, val, len);
      str_buf[len] = '\0';
      int_val = strtol(str_buf, nullptr, 10);
    } else {
      // The first allocation failed. val may be a temporary (stack, String),
      // so it is never kept as a pointer: keep the previous value instead.
      log_e("GUI control %u: no memory for a %u B value", id, (unsigned)len);
    }
  }


  void setIntValue(int32_t val) {
    Z2S_UiLockGuard ui_lock;
    int_val = val;
    if (type == Control::Type::Text && str_buf == nullptr) {
      reserve(z2s_strClassCap(11)); // "-2147483648"
    }
    if (str_buf && str_cap > 0) {
      snprintf(str_buf, str_cap + 1, "%ld", (long)val);
    } else {
      static_str_val = nullptr;
    }
  }


   void setLabel(const char *new_label, bool copy_to_heap = false) {
    if (!new_label) new_label = "";
    Z2S_UiLockGuard ui_lock;
    if (copy_to_heap) {
      size_t len = strlen(new_label);
      char *copy = static_cast<char *>(z2s_gui_malloc(len + 1));
      if (copy) {
        memcpy(copy, new_label, len + 1);
        if (label_is_heap && label) free(const_cast<char *>(label));
        label = copy;
        label_is_heap = true;
      }
    } else {
      if (label_is_heap && label) free(const_cast<char *>(label));
      label = new_label;
      label_is_heap = false;
    }
  }


  int32_t getValueInt() const {
    if (type == Control::Type::Number || type == Control::Type::Switcher ||
        type == Control::Type::Select || type == Control::Type::Option) {
      return int_val;
    }
    const char *s = getValueCstr();
    return (s && s[0] != '\0') ? strtol(s, nullptr, 10) : int_val;
  }

  double getValueDouble() const {
    const char *s = getValueCstr();
    return (s && s[0] != '\0') ? strtod(s, nullptr) : static_cast<double>(int_val);
  }

  bool hasValue() const {
    const char *s = getValueCstr();
    return (s && s[0] != '\0');
  }

  const char *getValueCstr() const {
    if (str_buf) return str_buf;
    if (static_str_val) return static_str_val;
    return "";
  }

  String getValue() const {
    if (str_buf) return String(str_buf);
    if (static_str_val) return String(static_str_val);
    return String(int_val);
  }
};

enum : uint8_t {
  Z2S_WS_EV_CONTROL = 0,  // event for a control, dispatched to its callback
  Z2S_WS_EV_CUSTOM  = 1,  // "uicc:<n>" custom command
};

enum : uint8_t {
  Z2S_WS_VAL_NONE   = 0,  // buttons, tabs: no value
  Z2S_WS_VAL_INT    = 1,  // nvalue / slvalue: setIntValue(num)
  Z2S_WS_VAL_SWITCH = 2,  // sactive / sinactive: int_val = num
  Z2S_WS_VAL_TEXT   = 3,  // tvalue: text (heap copy, may be nullptr if empty)
};

// Per-request state of a GET /api/ui stream (defined in Z2S_ESPUI.cpp).
struct Z2S_UiStreamState;

// Host names the GUI answers to, besides IP addresses, localhost and any
// *.local name (see Z2S_GUI_REQUEST_GUARD). Empty fields are unused.
#define Z2S_HOST_NAME_MAX 64
#define Z2S_HOST_NET_NAMES 2

struct Z2S_HostNames {
  char mdns[33] = {};                         // accepted exactly
  char net[Z2S_HOST_NET_NAMES][33] = {};      // network (DHCP) host names:
                                              // "<name>" or "<name>.<suffix>"
  char extra[Z2S_HOST_NAME_MAX + 1] = {};     // accepted exactly, also as
                                              // Origin; "*" = any Host
};

// The checks behind the guard (no I/O; exposed for tests).
//   host:   Host header value, "" if missing (then allowed: not a browser)
//   origin: Origin header value, "" if missing (then allowed)
bool Z2S_hostAllowed(const char *host, const Z2S_HostNames &names);
bool Z2S_originAllowed(const char *origin, const char *host,
                       const Z2S_HostNames &names);

// Copies a host name typed by a user into out: drops spaces, "scheme://",
// path, ":port" and a trailing dot. "" if nothing is left.
void Z2S_normalizeHostName(const char *in, char *out, size_t out_size);

struct Z2S_WsQueuedEvent {
  uint16_t id = 0;
  int8_t cb_type = 0;
  uint8_t kind = Z2S_WS_EV_CONTROL;
  uint8_t value_op = Z2S_WS_VAL_NONE;
  uint16_t text_len = 0;
  int32_t num = 0;
  char *text = nullptr;   // owned by the queue entry, freed after dispatch
};

class Z2S_ESPUIClass {
public:
  bool sliderContinuous = false;
  bool captivePortal = false;

  using WsConnectCallback_t = void (*)();
  using WsCustomCmdCallback_t = void (*)(uint16_t);
  using RestartRequestCallback_t = void (*)();

  void begin(const char *title, const char *username = nullptr,
             const char *password = nullptr, uint16_t port = 80);

  AsyncWebServer *WebServer() { return _server; }
  AsyncWebSocket *WebSocket() { return _ws; }

  void setOnWsConnectCallback(WsConnectCallback_t cb) { _on_ws_connect = cb; }
  // Most GUI windows (websocket clients) at once. Asked on every new
  // connection (async_tcp task, keep it fast); when there are more, the
  // oldest windows are closed with Z2S_WS_CLOSE_REPLACED and the page stops
  // reconnecting ("opened in another window"). nullptr: limit 5.
  using WsMaxClientsFn_t = uint8_t (*)();
  void setWsMaxClientsFn(WsMaxClientsFn_t fn) { _ws_max_clients_fn = fn; }
  static constexpr uint16_t Z2S_WS_CLOSE_REPLACED = 4001;
  // Closes every GUI window; the pages reload, and so ask for the password
  // if one is set now.
  void reloadWindows();
  static constexpr uint16_t Z2S_WS_CLOSE_RELOAD = 4002;
  void setOnWsCustomCmdCallback(WsCustomCmdCallback_t cb) { _on_ws_custom_cmd = cb; }
  // Called on loopTask (from loop()) when POST /restart asks for a graceful
  // restart while the loop is responsive.
  void setOnRestartRequestCallback(RestartRequestCallback_t cb) { _on_restart_request = cb; }

  // How long ago loopTask last ran ESPUI.loop().
  uint32_t loopStalledMs() const { return millis() - _last_loop_ms; }

  // Random per boot. Sent in /api/ui and in the WS "hello" so a page built
  // before a restart (control ids may differ) reloads instead of clicking
  // into a different layout.
  uint32_t bootId() const { return _boot_id; }

  // Task that runs loop() (nullptr until the first loop()).
  TaskHandle_t loopTask() const { return _loop_task; }

  // Names accepted by the request guard. Each field is normalized with
  // Z2S_normalizeHostName(). Any task, any time; takes effect for the next
  // request.
  void setHostNames(const Z2S_HostNames &names);
  bool requestHostAllowed(AsyncWebServerRequest *request) const;
  bool requestOriginAllowed(AsyncWebServerRequest *request) const;

  uint16_t addControl(Control::Type type, const char *label, const char *value = "",
                      Control::Color color = Control::Color::Dark,
                      uint16_t parent = Control::noParent,
                      BasicControl::Callback_t callback = nullptr,
                      void *user_data = nullptr);

  uint16_t addControl(Control::Type type, const char *label, const String &value,
                      Control::Color color = Control::Color::Dark,
                      uint16_t parent = Control::noParent,
                      BasicControl::Callback_t callback = nullptr,
                      void *user_data = nullptr);

  uint16_t addControl(Control::Type type, const char *label, long int value,
                      Control::Color color = Control::Color::Dark,
                      uint16_t parent = Control::noParent,
                      BasicControl::Callback_t callback = nullptr,
                      void *user_data = nullptr);

  BasicControl *getControl(uint16_t id);

  void updateControlValue(uint16_t id, const char *value);
  void updateControlValue(uint16_t id, const String &value);
  void updateControlValue(uint16_t id, long int value);

  void updateLabel(uint16_t id, const char *value)   { updateControlValue(id, value); }
  void updateLabel(uint16_t id, const String &value) { updateControlValue(id, value); }

  void updateText(uint16_t id, const char *value)    { updateControlValue(id, value); }
  void updateText(uint16_t id, const String &value)  { updateControlValue(id, value); }

  void updateNumber(uint16_t id, long int value)     { updateControlValue(id, value); }
  void updateSelect(uint16_t id, long int value)     { updateControlValue(id, value); }
  void updateSwitcher(uint16_t id, bool value)       { updateControlValue(id, (long)value); }

  void updateControlLabel(uint16_t id, const char *label);

  // Gives a control's value buffer room for cap characters now, at its final
  // size, so later updates are copied in place and never move it. Call it
  // right after addControl() for labels that get long dynamic text.
  bool reserveValue(uint16_t id, uint16_t cap);

  void setEnabled(uint16_t id, bool enable);
  void setPanelStyle(uint16_t id, const char *style);
  void setElementStyle(uint16_t id, const char *style);
  void setPanelWide(uint16_t id, bool wide);
  void setInputType(uint16_t id, const char *input_type);

  void flush(bool allow_wait = true);
  void loop();
  bool wsTextAll(const char *payload, size_t len, bool allow_wait = true);

  void _handleWsEvent(AsyncWebSocket *server, AsyncWebSocketClient *client,
                      AwsEventType type, void *arg, uint8_t *data, size_t len);
  size_t _fillUiLayoutChunk(uint8_t *buffer, size_t maxLen, Z2S_UiStreamState &st);

private:
  const char *_ui_title = "Z2S Control Panel";
  AsyncWebServer *_server = nullptr;
  AsyncWebSocket *_ws = nullptr;

  // Chunked control pool: a chunk is allocated once, never moved or freed,
  // so BasicControl pointers stay valid. A chunk pointer is published before
  // _control_count covers it, so readers below _control_count never see null.
  BasicControl *_chunks[Z2S_CONTROLS_CHUNKS] = {};
  uint8_t _chunk_count = 0;
  bool _ensureChunk(uint16_t idx);
  inline BasicControl &_ctrlAt(uint16_t idx) {
    return _chunks[idx / Z2S_CONTROLS_CHUNK][idx % Z2S_CONTROLS_CHUNK];
  }
  BasicControl _dummy_ctrl;

  uint16_t _control_count = 0;
  volatile bool _has_dirty_controls = false;
  volatile uint32_t _last_loop_ms = 0;
  bool _in_loop = false;                       // re-entrancy guard for loop()
  TaskHandle_t _loop_task = nullptr;           // task that runs loop() (loopTask)
  volatile uint32_t _busy_seq = 0;             // bumped for each "busy on" sent
  uint32_t _busy_acked = 0;                    // last _busy_seq answered by "busy off"
  volatile bool _restart_requested = false;    // graceful restart via loop()

  WsConnectCallback_t _on_ws_connect = nullptr;
  WsMaxClientsFn_t _ws_max_clients_fn = nullptr;
  WsCustomCmdCallback_t _on_ws_custom_cmd = nullptr;
  RestartRequestCallback_t _on_restart_request = nullptr;
  uint32_t _boot_id = 0;

  void _markDirty(BasicControl *ctrl, uint8_t flag);
  void _queueFromWs(AsyncWebSocketClient *client, Z2S_WsQueuedEvent &ev);
  void _sendBusy(AsyncWebSocketClient *client, uint32_t stalled_ms, bool dropped);
  void _dispatchControlEvent(const Z2S_WsQueuedEvent &ev);
};

extern Z2S_ESPUIClass ESPUI;

#endif // Z2S_ESPUI_H_
