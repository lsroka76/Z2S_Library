#include "z2s_lua_web_gui.h"

#if Z2S_ENABLE_LUA

#include <memory>
#include <Arduino.h>
#include <cstdio>
#include <cstring>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "Z2S_ESPUI.h"
#include "z2s_link.h"
#include "z2s_lua_engine.h"

namespace {

/*****************************************************************************/
// Static GUI IDs, Style Literals & State (0 Arduino String, 0 runtime DRAM)
/*****************************************************************************/

constexpr uint32_t LUA_GUI_REFRESH_MS = 1000;
constexpr uint32_t DELETE_CONFIRM_MS  = 5000;
constexpr size_t   CONSOLE_JSON_CAP   = 960;  // Safe inside Z2S_ESPUI s_batch_buf[1360]

// Split literals prevent HTML renderers from decoding entities on copy/paste;
// static_assert guarantees memcpy lengths can never go out of bounds.
static constexpr char HTML_ENT_AMP[] = "&" "amp;";
static constexpr char HTML_ENT_LT[]  = "&" "lt;";
static constexpr char HTML_ENT_GT[]  = "&" "gt;";

static_assert(sizeof(HTML_ENT_AMP) == 6, "HTML_ENT_AMP was mangled on copy/paste");
static_assert(sizeof(HTML_ENT_LT)  == 5, "HTML_ENT_LT was mangled on copy/paste");
static_assert(sizeof(HTML_ENT_GT)  == 5, "HTML_ENT_GT was mangled on copy/paste");

// Static-lifetime style literals required by Z2S_ESPUIClass::setElementStyle().
// Every variant explicitly sets both background and border-left so appending to
// wrap.style.cssText cleanly overrides previous states.
static constexpr const char* STYLE_SAFE_OK =
    "text-align:left;font-family:monospace;white-space:pre-wrap;"
    "border-left:3px solid #10b981;background:transparent;";
static constexpr const char* STYLE_SAFE_TRIP =
    "text-align:left;font-family:monospace;white-space:pre-wrap;"
    "border-left:3px solid #e74c3c;background:rgba(231,76,60,.14);";

static constexpr const char* STYLE_TEL_INFO =
    "text-align:left;font-family:monospace;font-size:12px;white-space:pre-wrap;"
    "border-left:3px solid #3b82f6;background:transparent;";
static constexpr const char* STYLE_TEL_OK =
    "text-align:left;font-family:monospace;font-size:12px;white-space:pre-wrap;"
    "border-left:3px solid #10b981;background:transparent;";
static constexpr const char* STYLE_TEL_ERR =
    "text-align:left;font-family:monospace;font-size:12px;white-space:pre-wrap;"
    "border-left:3px solid #e74c3c;background:rgba(231,76,60,.14);";

static constexpr const char* STYLE_EDITOR_WRAP =
    "background-color: transparent;";
static constexpr const char* STYLE_CONSOLE =
    "text-align:left;font-family:monospace;font-size:11.5px;white-space:pre-wrap;"
    "max-height:220px;overflow-y:auto;";

// Single-quoted HTML (0 double quotes / 0 newlines => 0 JSON escape expansion).
// Size: ~1,064 B -> ~1,210 B with /api/ui JSON envelope (< 1,360 B s_batch_buf).
#if Z2S_LUA_LEAN
  #define Z2S_LUA_MAX_SCRIPT_STR "12288"
#else
  #define Z2S_LUA_MAX_SCRIPT_STR "65536"
#endif
static const char LUA_EDITOR_HTML[] PROGMEM =
    "<textarea id='le' rows='24' maxlength='" Z2S_LUA_MAX_SCRIPT_STR "' spellcheck='false' "
    "placeholder='Lua script...' "
    "onfocus='if(!this.dataset.l){this.dataset.l=1;if(!this.value)document.getElementById(`ll`).click()}' "
    "oninput='document.getElementById(`ls`).textContent=this.value.length+`/" Z2S_LUA_MAX_SCRIPT_STR " B`'>"
    "</textarea>"
    "<div style='display:flex;gap:8px;align-items:center;margin-top:8px'>"
    "<button type='button' class='z2s-btn emerald' style='width:auto' "
    "onclick='let g=i=>document.getElementById(i),s=g(`ls`);s.textContent=`Saving...`;"
    "fetch(`/api/lua/script`,{method:`POST`,headers:{[`Content-Type`]:`text/x-lua`},body:g(`le`).value})"
    ".then(r=>r.text()).then(t=>s.textContent=t).catch(()=>s.textContent=`Err`)'>"
    "Save &" "amp; Reload</button>"
    "<button id='ll' type='button' class='z2s-btn' style='width:auto' "
    "onclick='let g=i=>document.getElementById(i),s=g(`ls`);s.textContent=`Loading...`;"
    "fetch(`/api/lua/script`).then(r=>r.text()).then(t=>{let e=g(`le`);"
    "e.value=t;e.dataset.l=1;s.textContent=t.length+` B`}).catch(()=>s.textContent=`Err`)'>"
    "Load</button>"
    "<span id='ls' style='font:12px monospace'>Ready</span></div>";

static_assert(sizeof(LUA_EDITOR_HTML) < 1120,
              "LUA_EDITOR_HTML must fit inside Z2S_ESPUI s_batch_buf[1360] with JSON envelope");

uint16_t s_tab_lua            = Control::noParent;
uint16_t s_lbl_safemode       = Control::noParent;
uint16_t s_btn_clear_safemode = Control::noParent;
uint16_t s_lbl_telemetry      = Control::noParent;
uint16_t s_lbl_editor         = Control::noParent;
uint16_t s_btn_reload_fs      = Control::noParent;
uint16_t s_btn_stop_vm        = Control::noParent;
uint16_t s_btn_delete_script  = Control::noParent;
uint16_t s_lbl_console        = Control::noParent;
uint16_t s_btn_clear_console  = Control::noParent;
uint16_t s_lbl_mem            = Control::noParent;  // lean: memory settings card
uint16_t s_num_arena_kb       = Control::noParent;
uint16_t s_num_guard_free_kb  = Control::noParent;
uint16_t s_num_guard_block_kb = Control::noParent;
uint16_t s_btn_mem_save       = Control::noParent;
uint16_t s_lbl_link           = Control::noParent;  // gateway link card
uint16_t s_txt_link_key       = Control::noParent;

bool     s_gui_built          = false;
bool     s_routes_registered  = false;
uint32_t s_last_refresh_ms    = 0;
uint32_t s_delete_armed_ms    = 0;

uint32_t s_last_status_hash   = 0;
uint32_t s_last_console_hash  = 0;
bool     s_last_safemode_ui   = false;
uint16_t s_sw_autostart       = Control::noParent;
bool     s_last_autostart_ui  = true;

// Dedicated PSRAM buffers for /api/lua/script HTTP GET/POST (allocated once)
char*             s_http_get_buf  = nullptr;
char*             s_http_post_buf = nullptr;
size_t            s_http_get_len  = 0;
size_t            s_http_post_len = 0;
bool              s_post_overflow = false;
#if Z2S_LUA_LEAN
// Lean: s_http_post_buf is allocated per request, with the size of its body
size_t                 s_http_post_cap = 0;
bool                   s_post_oom      = false;
AsyncWebServerRequest* s_post_owner    = nullptr;  // request the buffer belongs to

void releasePostBuf() {
  if (s_http_post_buf) { free(s_http_post_buf); s_http_post_buf = nullptr; }
  s_http_post_cap = 0;
  s_http_post_len = 0;
  s_post_overflow = false;
  s_post_oom      = false;
  s_post_owner    = nullptr;
}
#endif
StaticSemaphore_t s_get_mtx_buf   = {};
StaticSemaphore_t s_post_mtx_buf  = {};
SemaphoreHandle_t s_get_mtx       = nullptr;
SemaphoreHandle_t s_post_mtx      = nullptr;

/*****************************************************************************/
// Helpers (zero heap)
/*****************************************************************************/

uint32_t fnv1a32(const char* s, size_t len) {
  uint32_t h = 2166136261UL;
  for (size_t i = 0; i < len; ++i) {
    h ^= static_cast<uint8_t>(s[i]);
    h *= 16777619UL;
  }
  return h;
}

const char* luaStateName(Z2S_LuaState st) {
  switch (st) {
    case Z2S_LuaState::UNINITIALIZED: return "UNINITIALIZED";
    case Z2S_LuaState::NO_SCRIPT:     return "NO SCRIPT";
    case Z2S_LuaState::RUNNING:       return "RUNNING";
    case Z2S_LuaState::ERROR:         return "ERROR";
    case Z2S_LuaState::SAFE_MODE:     return "SAFE MODE";
    case Z2S_LuaState::STOPPED:       return "STOPPED";
    default:                          return "UNKNOWN";
  }
}

size_t escapeHtml(const char* src, char* dst, size_t dst_cap) {
  if (!dst || dst_cap == 0) return 0;
  size_t w = 0;
  if (!src) {
    dst[0] = '\0';
    return 0;
  }
  for (size_t i = 0; src[i] != '\0'; ++i) {
    const char* rep = nullptr;
    size_t rlen = 0;
    switch (src[i]) {
      case '&': rep = HTML_ENT_AMP; rlen = sizeof(HTML_ENT_AMP) - 1; break;
      case '<': rep = HTML_ENT_LT;  rlen = sizeof(HTML_ENT_LT)  - 1; break;
      case '>': rep = HTML_ENT_GT;  rlen = sizeof(HTML_ENT_GT)  - 1; break;
      default:  break;
    }
    if (rep) {
      if (w + rlen >= dst_cap) break;
      memcpy(dst + w, rep, rlen);
      w += rlen;
    } else {
      if (w + 1 >= dst_cap) break;
      dst[w++] = src[i];
    }
  }
  dst[w] = '\0';
  return w;
}

// Formats the newest tail of the console ring buffer, HTML-escaped and guaranteed
// to fit inside max_json_bytes after Z2S_ESPUI's appendEscapedJson() pass.
// Drops any clipped leading line caused by truncation or ring-buffer wrap.
void formatConsoleTailForBatch(
    const char* raw, size_t raw_len,
    char* dst, size_t dst_cap, size_t max_json_bytes,
    bool ring_wrapped = false) {
  if (!dst || dst_cap == 0) return;
  if (!raw || raw_len == 0) {
    snprintf(dst, dst_cap, "(empty)");
    return;
  }

  constexpr size_t kAmpLen = sizeof(HTML_ENT_AMP) - 1;
  constexpr size_t kLtLen  = sizeof(HTML_ENT_LT)  - 1;
  constexpr size_t kGtLen  = sizeof(HTML_ENT_GT)  - 1;

  size_t json_cost = 0;
  size_t html_cost = 0;
  size_t start     = raw_len;

  while (start > 0) {
    char c = raw[start - 1];
    size_t h_add = 1;
    size_t j_add = 1;

    if (c == '&')      { h_add = kAmpLen; j_add = kAmpLen; }
    else if (c == '<') { h_add = kLtLen;  j_add = kLtLen;  }
    else if (c == '>') { h_add = kGtLen;  j_add = kGtLen;  }
    else if (c == '"' || c == '\\' || c == '\n' || c == '\r' || c == '\t') {
      h_add = 1; j_add = 2;
    } else if (static_cast<uint8_t>(c) < 0x20) {
      h_add = 0; j_add = 0;
    }

    if ((json_cost + j_add) > max_json_bytes || (html_cost + h_add + 1) >= dst_cap) {
      break;
    }
    json_cost += j_add;
    html_cost += h_add;
    start--;
  }

  // Advance forward past any clipped leading fragment (only shrinks output)
  if ((start > 0 && raw[start - 1] != '\n') || (start == 0 && ring_wrapped)) {
    const void* nl_ptr = memchr(raw + start, '\n', raw_len - start);
    if (nl_ptr != nullptr) {
      size_t nl_idx = static_cast<size_t>(
          static_cast<const char*>(nl_ptr) - raw);
      if (nl_idx + 1 < raw_len) {
        start = nl_idx + 1;
      }
    }
  }

  size_t w = 0;
  for (size_t i = start; i < raw_len; ++i) {
    char c = raw[i];
    if (c == '&') {
      memcpy(dst + w, HTML_ENT_AMP, kAmpLen); w += kAmpLen;
    } else if (c == '<') {
      memcpy(dst + w, HTML_ENT_LT,  kLtLen);  w += kLtLen;
    } else if (c == '>') {
      memcpy(dst + w, HTML_ENT_GT,  kGtLen);  w += kGtLen;
    } else if (static_cast<uint8_t>(c) >= 0x20 || c == '\n' || c == '\r' || c == '\t') {
      dst[w++] = c;
    }
  }
  dst[w] = '\0';
}

/*****************************************************************************/
// Z2S_ESPUI Button Callbacks (dispatched on loopTask by ESPUI.loop())
/*****************************************************************************/

void onClearSafeModeBtn(BasicControl* /*sender*/, int type, void* /*param*/) {
  if (type != B_UP) return;
  Z2S_LuaEngine::instance().clearSafeMode(true);
  Z2S_loopLuaWebGUI(true);
}

void onReloadFsBtn(BasicControl* /*sender*/, int type, void* /*param*/) {
  if (type != B_UP) return;
  Z2S_LuaEngine::instance().requestReloadFromFS(false, false);
  Z2S_loopLuaWebGUI(true);
}

void onStopVmBtn(BasicControl* /*sender*/, int type, void* /*param*/) {
  if (type != B_UP) return;
  Z2S_LuaEngine::instance().stopVM();
  Z2S_loopLuaWebGUI(true);
}

void onAutostartSwitch(BasicControl* /*sender*/, int type, void* /*param*/) {
  if (type != S_ACTIVE && type != S_INACTIVE) return;
  bool enabled = (type == S_ACTIVE);
  s_last_autostart_ui = enabled;
  Z2S_LuaEngine::instance().setAutostart(enabled);
  Z2S_loopLuaWebGUI(true);
}

void onDeleteScriptBtn(BasicControl* /*sender*/, int type, void* /*param*/) {
  if (type != B_UP) return;

  uint32_t now = millis();
  if (s_delete_armed_ms != 0 && (now - s_delete_armed_ms) <= DELETE_CONFIRM_MS) {
    s_delete_armed_ms = 0;
    ESPUI.updateControlValue(s_btn_delete_script, "Delete Script");
    Z2S_LuaEngine::instance().deleteScriptAndStop();
    Z2S_loopLuaWebGUI(true);
  } else {
    s_delete_armed_ms = now ? now : 1;
    ESPUI.updateControlValue(s_btn_delete_script, "Confirm Delete?");
  }
}

#if Z2S_LUA_LEAN
// Number controls only need their value kept; the Save button reads them.
void onMemNumber(BasicControl* /*sender*/, int /*type*/, void* /*param*/) {}

void onMemSaveBtn(BasicControl* /*sender*/, int type, void* /*param*/) {
  if (type != B_UP) return;
  auto val = [](uint16_t id) -> uint16_t {
    BasicControl* c = ESPUI.getControl(id);
    int32_t v = c ? c->getValueInt() : 0;
    return static_cast<uint16_t>(v < 0 ? 0 : (v > 1000 ? 1000 : v));
  };
  Z2S_LuaMemSettings ms{};
  ms.arena_kb       = val(s_num_arena_kb);
  ms.guard_free_kb  = val(s_num_guard_free_kb);
  ms.guard_block_kb = val(s_num_guard_block_kb);
  Z2S_LuaEngine::instance().setMemSettings(ms);
  // show the clamped values that were stored
  Z2S_LuaEngine::instance().getMemSettings(ms);
  ESPUI.updateNumber(s_num_arena_kb, ms.arena_kb);
  ESPUI.updateNumber(s_num_guard_free_kb, ms.guard_free_kb);
  ESPUI.updateNumber(s_num_guard_block_kb, ms.guard_block_kb);
}
#endif

// The text control only keeps the typed key; the Save button takes it over.
void onLinkKeyText(BasicControl* /*sender*/, int /*type*/, void* /*param*/) {}

const char* s_link_note = nullptr;   // answer to the last Save / Remove

void onLinkSaveBtn(BasicControl* /*sender*/, int type, void* /*param*/) {
  if (type != B_UP) return;
  BasicControl* c = ESPUI.getControl(s_txt_link_key);
  const char* key = c ? c->getValueCstr() : "";
  const size_t n = strlen(key);
  if (n < Z2S_LINK_KEY_MIN || n > Z2S_LINK_KEY_MAX) {
    s_link_note = "NOT SAVED: the key needs 12-63 characters";
  } else {
    s_link_note = Z2S_linkSetKey(key) ? "Key saved" : "NOT SAVED: flash write failed";
  }
  ESPUI.updateText(s_txt_link_key, "");   // never shown again
  Z2S_loopLuaWebGUI(true);
}

void onLinkRemoveBtn(BasicControl* /*sender*/, int type, void* /*param*/) {
  if (type != B_UP) return;
  s_link_note = Z2S_linkSetKey(nullptr) ? "Key removed" : "NOT REMOVED: flash write failed";
  ESPUI.updateText(s_txt_link_key, "");
  Z2S_loopLuaWebGUI(true);
}

void onClearConsoleBtn(BasicControl* /*sender*/, int type, void* /*param*/) {
  if (type != B_UP) return;
  Z2S_LuaEngine::instance().clearConsoleLog();
  Z2S_loopLuaWebGUI(true);
}

}  // namespace

/*****************************************************************************/
// Public Build / HTTP Endpoints / Loop Refresh
/*****************************************************************************/

void Z2S_buildLuaWebGUI() {
  if (s_gui_built) return;

  if (!s_post_mtx) s_post_mtx = xSemaphoreCreateMutexStatic(&s_post_mtx_buf);
#if Z2S_LUA_LEAN
  // Lean (internal RAM): no permanent HTTP buffers. GET reads the script into
  // a temporary buffer per request; POST allocates on the first body chunk
  // and frees after the save (see Z2S_registerLuaHttpEndpoints()).
  if (!s_get_mtx) s_get_mtx = s_post_mtx;
#else
  if (!s_get_mtx)  s_get_mtx  = xSemaphoreCreateMutexStatic(&s_get_mtx_buf);

  if (!s_http_get_buf) {
    s_http_get_buf = static_cast<char*>(
        z2s_gui_malloc(Z2S_LuaEngine::MAX_SCRIPT_BYTES + 1));
  }
  if (!s_http_post_buf) {
    s_http_post_buf = static_cast<char*>(
        z2s_gui_malloc(Z2S_LuaEngine::MAX_SCRIPT_BYTES + 1));
  }
#endif

  s_tab_lua = ESPUI.addControl(
      Control::Type::Tab, "Lua", "Lua", Control::Color::Dark);

  // 1. Safe-Mode Status Card (wide root Label + inline recovery Button)
  s_lbl_safemode = ESPUI.addControl(
      Control::Type::Label, "Safe Mode Status",
      "Normal mode (boot crash guard active)",
      Control::Color::Emerald, s_tab_lua);
  ESPUI.setPanelWide(s_lbl_safemode, true);
  ESPUI.setElementStyle(s_lbl_safemode, STYLE_SAFE_OK);

  s_btn_clear_safemode = ESPUI.addControl(
      Control::Type::Button, "Recovery", "Clear Safe Mode & Reload",
      Control::Color::Alizarin, s_lbl_safemode, onClearSafeModeBtn);
  ESPUI.setEnabled(s_btn_clear_safemode, false);

  // 2. Live VM Telemetry Card
  s_lbl_telemetry = ESPUI.addControl(
      Control::Type::Label, "Lua VM Telemetry", "Initializing...",
      Control::Color::Peterriver, s_tab_lua);
  ESPUI.setPanelWide(s_lbl_telemetry, true);
  ESPUI.setElementStyle(s_lbl_telemetry, STYLE_TEL_INFO);

#if Z2S_LUA_LEAN
  // 2b. Memory settings (no-PSRAM boards only)
  {
    Z2S_LuaMemSettings ms{};
    Z2S_LuaEngine::instance().getMemSettings(ms);
    s_lbl_mem = ESPUI.addControl(
        Control::Type::Label, "Lua Memory (no PSRAM)",
        "Arena: memory for the Lua VM, taken while a script is loaded. "
        "A new size applies after a restart. "
        "Guard: Lua stops and frees its arena when the gateway's free heap "
        "stays below these values for 3 s, or its largest free block does "
        "while Supla is not connected (a new TLS connection needs it). "
        "Lua then starts again by itself once memory recovers "
        "(after 5/15/60 min, at most 3 times in 24 h).",
        Control::Color::Dark, s_tab_lua);
    ESPUI.setPanelWide(s_lbl_mem, true);
    s_num_arena_kb = ESPUI.addControl(
        Control::Type::Number, "Arena (KB, 24-48)", static_cast<long int>(ms.arena_kb),
        Control::Color::Dark, s_lbl_mem, onMemNumber);
    s_num_guard_free_kb = ESPUI.addControl(
        Control::Type::Number, "Guard: min free heap (KB, 12-64)",
        static_cast<long int>(ms.guard_free_kb),
        Control::Color::Dark, s_lbl_mem, onMemNumber);
    s_num_guard_block_kb = ESPUI.addControl(
        Control::Type::Number, "Guard: min largest block (KB, 8-40)",
        static_cast<long int>(ms.guard_block_kb),
        Control::Color::Dark, s_lbl_mem, onMemNumber);
    s_btn_mem_save = ESPUI.addControl(
        Control::Type::Button, "Memory", "Save",
        Control::Color::Dark, s_lbl_mem, onMemSaveBtn);
  }
#endif

  // 2c. Gateway link (z2s.send / z2s.on_message)
  s_lbl_link = ESPUI.addControl(
      Control::Type::Label, "Gateway Link", "",
      Control::Color::Dark, s_tab_lua);
  ESPUI.setPanelWide(s_lbl_link, true);
  ESPUI.setElementStyle(s_lbl_link, STYLE_TEL_INFO);
  s_txt_link_key = ESPUI.addControl(
      Control::Type::Text, "Link key (12-63 characters, the same on every gateway)", "",
      Control::Color::Dark, s_lbl_link, onLinkKeyText);
  ESPUI.addControl(
      Control::Type::Button, "Link key", "Save key",
      Control::Color::Dark, s_lbl_link, onLinkSaveBtn);
  ESPUI.addControl(
      Control::Type::Button, "Link key", "Remove key",
      Control::Color::Dark, s_lbl_link, onLinkRemoveBtn);

  // 3. Script Editor Card (static Flash DROM pointer -> 0 RAM copy)
  s_lbl_editor = ESPUI.addControl(
      Control::Type::Label, "Lua Script Editor", LUA_EDITOR_HTML,
      Control::Color::Dark, s_tab_lua);
  ESPUI.setPanelWide(s_lbl_editor, true);
  ESPUI.setElementStyle(s_lbl_editor, STYLE_EDITOR_WRAP);

  s_btn_reload_fs = ESPUI.addControl(
      Control::Type::Button, "Reload", "Reload from Flash",
      Control::Color::Peterriver, s_lbl_editor, onReloadFsBtn);

  s_btn_stop_vm = ESPUI.addControl(
      Control::Type::Button, "Stop", "Stop VM",
      Control::Color::Carrot, s_lbl_editor, onStopVmBtn);

  Z2S_LuaStatus init_st{};
  Z2S_LuaEngine::instance().getStatus(init_st);
  s_last_autostart_ui = init_st.autostart_enabled;

  s_sw_autostart = ESPUI.addControl(
      Control::Type::Switcher, "Autostart on Boot",
      init_st.autostart_enabled ? 1L : 0L,
      Control::Color::Emerald, s_lbl_editor, onAutostartSwitch);

  s_btn_delete_script = ESPUI.addControl(
      Control::Type::Button, "Delete", "Delete Script",
      Control::Color::Alizarin, s_lbl_editor, onDeleteScriptBtn);

  // 4. Live Console Output Card (tail-capped for s_batch_buf)
  s_lbl_console = ESPUI.addControl(
      Control::Type::Label, "Lua Console Output", "(empty)",
      Control::Color::Dark, s_tab_lua);
  ESPUI.setPanelWide(s_lbl_console, true);
  ESPUI.setElementStyle(s_lbl_console, STYLE_CONSOLE);

  s_btn_clear_console = ESPUI.addControl(
      Control::Type::Button, "Console", "Clear Console",
      Control::Color::Wetasphalt, s_lbl_console, onClearConsoleBtn);

  s_gui_built = true;
  Z2S_loopLuaWebGUI(true);
}

void Z2S_registerLuaHttpEndpoints() {
  AsyncWebServer* srv = ESPUI.WebServer();
  if (s_routes_registered || !srv) {
    return;
  }

  // GET /api/lua/script — chunked PSRAM stream (zero Arduino String)
  srv->on(
      "/api/lua/script", HTTP_GET,
      [](AsyncWebServerRequest* request) {
#if Z2S_LUA_LEAN
        // one buffer of the script's size, sent from directly and freed with
        // the response
        size_t tmp_len = 0;
        bool   oom     = false;
        std::shared_ptr<char> tmp(
            Z2S_LuaEngine::instance().readStoredScriptAlloc(tmp_len, &oom), free);
        if (oom) {
          request->send(503, "text/plain", "Lua buffer unavailable (heap)");
          return;
        }
        AsyncWebServerResponse* sresp = request->beginChunkedResponse(
            "text/plain; charset=utf-8",
            [tmp, tmp_len](uint8_t* buffer, size_t maxLen, size_t index) -> size_t {
              if (index >= tmp_len) return 0;
              size_t chunk = (tmp_len - index < maxLen) ? (tmp_len - index) : maxLen;
              memcpy(buffer, tmp.get() + index, chunk);
              return chunk;
            });
        sresp->addHeader("Cache-Control", "no-store");
        sresp->addHeader("Connection", "close");
        request->send(sresp);
        return;
#endif
        if (!s_http_get_buf || !s_get_mtx) {
          request->send(503, "text/plain", "Lua buffer unavailable");
          return;
        }
        if (xSemaphoreTake(s_get_mtx, pdMS_TO_TICKS(200)) != pdTRUE) {
          request->send(503, "text/plain", "Busy");
          return;
        }

        size_t len = 0;
        Z2S_LuaEngine::instance().readStoredScript(
            s_http_get_buf, Z2S_LuaEngine::MAX_SCRIPT_BYTES + 1, len);
        s_http_get_len = len;
        xSemaphoreGive(s_get_mtx);

        AsyncWebServerResponse* resp = request->beginChunkedResponse(
            "text/plain; charset=utf-8",
            [len](uint8_t* buffer, size_t maxLen, size_t index) -> size_t {
              if (index >= len || !s_http_get_buf) return 0;
              if (xSemaphoreTake(s_get_mtx, pdMS_TO_TICKS(50)) != pdTRUE) return 0;

              size_t avail = (index < s_http_get_len) ? (s_http_get_len - index) : 0;
              size_t chunk = (avail < maxLen) ? avail : maxLen;
              if (chunk > 0) {
                memcpy(buffer, s_http_get_buf + index, chunk);
              }
              xSemaphoreGive(s_get_mtx);
              return chunk;
            });
        resp->addHeader("Cache-Control", "no-store");
        resp->addHeader("Connection", "close");
        request->send(resp);
      });

  // POST /api/lua/script — raw body into PSRAM staging buffer, validate, then save & reload
  srv->on(
      "/api/lua/script", HTTP_POST,
      [](AsyncWebServerRequest* request) {
#if Z2S_LUA_LEAN
        // Free the per-request body buffer on every return path. Body and
        // request callbacks both run in the async_tcp task.
        if (s_post_owner && s_post_owner != request) {
          request->send(503, "text/plain", "Busy");  // a newer save took over
          return;
        }
        struct PostBufRelease {
          ~PostBufRelease() { releasePostBuf(); }
        } post_buf_release;
        if (!s_post_mtx) {
#else
        if (!s_http_post_buf || !s_post_mtx) {
#endif
          request->send(503, "text/plain", "Lua buffer unavailable");
          return;
        }
        if (xSemaphoreTake(s_post_mtx, pdMS_TO_TICKS(500)) != pdTRUE) {
          request->send(503, "text/plain", "Busy");
          return;
        }

        bool overflow   = s_post_overflow;
        size_t body_len = s_http_post_len;
        s_post_overflow = false;
        s_http_post_len = 0;

#if Z2S_LUA_LEAN
        if (s_post_oom) {
          xSemaphoreGive(s_post_mtx);
          request->send(503, "text/plain",
                        "Error: not enough free gateway memory to save");
          return;
        }
#endif
        if (overflow) {
          xSemaphoreGive(s_post_mtx);
          request->send(413, "text/plain", "Error: script exceeds " Z2S_LUA_MAX_SCRIPT_STR " B");
          return;
        }

        if (body_len == 0) {
          xSemaphoreGive(s_post_mtx);
          if (request->contentLength() > 0) {
            log_e("[LUA] POST body missing (Content-Length=%u, Content-Type=%s)",
                  static_cast<unsigned>(request->contentLength()),
                  request->contentType().c_str());
            request->send(400, "text/plain", "Error: body not received");
            return;
          }
          request->send(400, "text/plain",
                        "Empty script (use Delete Script to clear)");
          return;
        }

        // Also reject whitespace-only submissions (valid Lua chunk, but wipes script)
        bool has_code = false;
        for (size_t i = 0; i < body_len; ++i) {
          char c = s_http_post_buf[i];
          if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
            has_code = true;
            break;
          }
        }
        if (!has_code) {
          xSemaphoreGive(s_post_mtx);
          request->send(400, "text/plain",
                        "Empty script (use Delete Script to clear)");
          return;
        }

        // Pre-save syntax gate: rejects broken Lua without touching LittleFS or running VM
        char err_buf[192];
        bool src_taken = false;
        bool syntax_ok = Z2S_LuaEngine::instance().validateSyntax(
            s_http_post_buf, body_len, err_buf, sizeof(err_buf),
            /*log_to_console=*/true, &src_taken);
        if (src_taken) s_http_post_buf = nullptr;  // the Lua task frees it
        if (!syntax_ok) {
          xSemaphoreGive(s_post_mtx);
          request->send(400, "text/plain", err_buf);
          return;
        }

#if Z2S_LUA_LEAN
        // free the body before the Lua task reads the script back
        bool ok = Z2S_LuaEngine::instance().saveScript(s_http_post_buf, body_len);
        releasePostBuf();
        if (ok) ok = Z2S_LuaEngine::instance().reloadSavedScript();
#else
        bool ok = Z2S_LuaEngine::instance().saveAndReload(s_http_post_buf, body_len);
#endif
        xSemaphoreGive(s_post_mtx);

        if (ok) {
          char reply[64];
          snprintf(reply, sizeof(reply), "Saved & reloading (%u B)",
                   static_cast<unsigned>(body_len));
          request->send(200, "text/plain", reply);
        } else {
          request->send(500, "text/plain", "Save failed (check telemetry)");
        }
      },
      nullptr,
      [](AsyncWebServerRequest* request, uint8_t* data, size_t len,
         size_t index, size_t total) {
#if Z2S_LUA_LEAN
        // Body, request and disconnect callbacks all run in the async_tcp task
        if (index == 0) {
          releasePostBuf();  // a newer save wins over an unfinished one
          s_post_owner = request;
          request->onDisconnect([request]() {
            if (s_post_owner == request) releasePostBuf();  // aborted upload
          });
          if (total > Z2S_LuaEngine::MAX_SCRIPT_BYTES) {
            s_post_overflow = true;  // answered with 413
          } else {
            s_http_post_buf = static_cast<char*>(malloc(total + 1));
            if (s_http_post_buf) {
              s_http_post_cap = total;
            } else {
              s_post_oom = true;     // answered with 503
            }
          }
        }
        if (s_post_owner != request || !s_http_post_buf) return;
        if (index + len > s_http_post_cap) {
          s_post_overflow = true;
          return;
        }
#else
        (void)request;
#endif
        if (!s_http_post_buf || !s_post_mtx) return;
        if (xSemaphoreTake(s_post_mtx, pdMS_TO_TICKS(200)) != pdTRUE) return;

        if (index == 0) {
          s_http_post_len = 0;
          s_post_overflow = (total > Z2S_LuaEngine::MAX_SCRIPT_BYTES);
        }

        if (s_post_overflow ||
            (index + len) > Z2S_LuaEngine::MAX_SCRIPT_BYTES) {
          s_post_overflow = true;
          xSemaphoreGive(s_post_mtx);
          return;
        }

        if (len > 0 && data) {
          memcpy(s_http_post_buf + index, data, len);
        }
        size_t end_pos = index + len;
        if (end_pos > s_http_post_len) {
          s_http_post_len = end_pos;
        }
        if (end_pos == total) {
          s_http_post_buf[end_pos] = '\0';
        }
        xSemaphoreGive(s_post_mtx);
      });

  s_routes_registered = true;
  log_i("[LUA] Registered /api/lua/script endpoints on Z2S_ESPUI");
}

void Z2S_loopLuaWebGUI(bool force) {
  if (!s_gui_built) return;

  uint32_t now = millis();

  if (s_delete_armed_ms != 0 && (now - s_delete_armed_ms) > DELETE_CONFIRM_MS) {
    s_delete_armed_ms = 0;
    ESPUI.updateControlValue(s_btn_delete_script, "Delete Script");
  }

  if (!force && (now - s_last_refresh_ms) < LUA_GUI_REFRESH_MS) {
    return;
  }
  s_last_refresh_ms = now;

  Z2S_LuaStatus st{};
  Z2S_LuaEngine::instance().getStatus(st);

  // 1. Safe-Mode banner
  if (force || st.safe_mode != s_last_safemode_ui) {
    s_last_safemode_ui = st.safe_mode;
    if (st.safe_mode) {
      char banner[160];
      snprintf(banner, sizeof(banner),
               "SAFE MODE ACTIVE: Script disabled after %u crash resets.\n"
               "Save a fixed script or click Clear Safe Mode & Reload.",
               static_cast<unsigned>(st.crash_count));
      ESPUI.setElementStyle(s_lbl_safemode, STYLE_SAFE_TRIP);
      ESPUI.updateControlValue(s_lbl_safemode, banner);
      ESPUI.setEnabled(s_btn_clear_safemode, true);
    } else {
      char banner[96];
      snprintf(banner, sizeof(banner),
               "Normal mode (boot crash counter: %u / %u)",
               static_cast<unsigned>(st.crash_count),
               static_cast<unsigned>(Z2S_LuaEngine::MAX_BOOT_CRASHES));
      ESPUI.setElementStyle(s_lbl_safemode, STYLE_SAFE_OK);
      ESPUI.updateControlValue(s_lbl_safemode, banner);
      ESPUI.setEnabled(s_btn_clear_safemode, false);
    }
  }

  // 2. Autostart on Boot switcher sync
  if (force || st.autostart_enabled != s_last_autostart_ui) {
    s_last_autostart_ui = st.autostart_enabled;
    ESPUI.updateSwitcher(s_sw_autostart, st.autostart_enabled);
  }

  // 2b. Gateway link status (updateControlValue() skips an unchanged text)
  {
    Z2S_LinkStatus ls{};
    Z2S_linkGetStatus(ls);
    char buf[240];
    snprintf(buf, sizeof(buf),
             "Messages between gateways (z2s.send, z2s.on_message)\n"
             "Key:     %s\n"
             "State:   %s\n"
             "Sent:    %lu ok | %lu failed | %u waiting\n"
             "Received: %lu | %lu with a wrong key%s%s",
             ls.has_key ? "set" : "not set",
             ls.open ? "listening on UDP port 1235" : "off",
             static_cast<unsigned long>(ls.stats.sent),
             static_cast<unsigned long>(ls.stats.failed),
             static_cast<unsigned>(ls.pending),
             static_cast<unsigned long>(ls.stats.received),
             static_cast<unsigned long>(ls.stats.bad),
             s_link_note ? "\n" : "", s_link_note ? s_link_note : "");
    ESPUI.updateControlValue(s_lbl_link, buf);
  }

  // 3. Telemetry (scoped stack buffers: 640 B, never overlaps console buffers)
  {
    char err_esc[192];
    escapeHtml(st.last_error[0] ? st.last_error : "none",
               err_esc, sizeof(err_esc));

    char tel_buf[576];
    int tel_len = snprintf(
        tel_buf, sizeof(tel_buf),
        "State:   %s | Autostart: %s\n"
        "Script:  %u / %u B\n"
#if Z2S_LUA_LEAN
        "Arena:   %u B used | %u B peak | %u B size (largest free: %u B)\n"
#else
        "PSRAM:   %u B used | %u B peak | %u B arena (largest free: %u B)\n"
#endif
        "Events:  %lu processed | %lu dropped | %lu watchdog trips\n"
        "Stack:   %u B min free\n"
        "Error:   %s",
        luaStateName(st.state),
        st.autostart_enabled ? "ON" : "OFF",
        static_cast<unsigned>(st.script_size),
        static_cast<unsigned>(Z2S_LuaEngine::MAX_SCRIPT_BYTES),
        static_cast<unsigned>(st.used_bytes),
        static_cast<unsigned>(st.peak_bytes),
        static_cast<unsigned>(st.arena_bytes),
        static_cast<unsigned>(st.largest_free_block),
        static_cast<unsigned long>(st.events_processed),
        static_cast<unsigned long>(st.events_dropped),
        static_cast<unsigned long>(st.watchdog_trips),
        static_cast<unsigned>(st.stack_free_min),
        err_esc);
#if Z2S_LUA_LEAN
    // heap-guard auto-restart line, e.g. "Auto:    Lua auto-restarted (2/3 in 24 h)"
    if (st.auto_note[0] && tel_len > 0 &&
        static_cast<size_t>(tel_len) < sizeof(tel_buf) - 1) {
      char note_esc[96];
      escapeHtml(st.auto_note, note_esc, sizeof(note_esc));
      int m = snprintf(tel_buf + tel_len, sizeof(tel_buf) - tel_len,
                       "\nAuto:    %s", note_esc);
      if (m > 0) tel_len += m;
    }
#endif

    if (tel_len > 0) {
      size_t n = (static_cast<size_t>(tel_len) < sizeof(tel_buf))
                     ? static_cast<size_t>(tel_len)
                     : (sizeof(tel_buf) - 1);
      uint32_t h = fnv1a32(tel_buf, n);
      if (force || h != s_last_status_hash) {
        s_last_status_hash = h;
        const char* style = STYLE_TEL_INFO;
        if (st.state == Z2S_LuaState::RUNNING) {
          style = STYLE_TEL_OK;
        } else if (st.state == Z2S_LuaState::ERROR ||
                   st.state == Z2S_LuaState::SAFE_MODE) {
          style = STYLE_TEL_ERR;
        }
        ESPUI.setElementStyle(s_lbl_telemetry, style);
        ESPUI.updateControlValue(s_lbl_telemetry, tel_buf);
      }
    }
  }

  // 4. Console output. The ~1.8 KB scratch buffers are taken on first use
  // (PSRAM on S3, internal RAM on C6), so a gateway with Lua switched off
  // never pays for them and they stay off the loopTask stack.
  {
    constexpr size_t RAW_CAP = Z2S_LuaEngine::CONSOLE_BUF_SIZE;
    constexpr size_t ESC_CAP = 1024;
    static char *raw_log = nullptr;
    static char *esc_log = nullptr;
    if (!raw_log) raw_log = static_cast<char *>(z2s_gui_calloc(1, RAW_CAP));
    if (!esc_log) esc_log = static_cast<char *>(z2s_gui_calloc(1, ESC_CAP));
    if (!raw_log || !esc_log) return;  // low heap: try again next refresh

    bool console_wrapped = false;
    size_t raw_len = Z2S_LuaEngine::instance().copyConsoleLog(
        raw_log, RAW_CAP, &console_wrapped);
    uint32_t chash = fnv1a32(raw_log, raw_len);

    if (force || chash != s_last_console_hash) {
      s_last_console_hash = chash;
      formatConsoleTailForBatch(
          raw_log, raw_len, esc_log, ESC_CAP,
          CONSOLE_JSON_CAP, console_wrapped);
      ESPUI.updateControlValue(s_lbl_console, esc_log);
    }
  }
}

#else
typedef int z2s_lua_web_gui_disabled_stub_t;
#endif  // Z2S_ENABLE_LUA