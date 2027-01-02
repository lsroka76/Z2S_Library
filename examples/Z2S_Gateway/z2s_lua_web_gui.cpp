#include "z2s_lua_web_gui.h"

#if Z2S_ENABLE_LUA

#include <memory>
#include <Arduino.h>
#include <ArduinoJson.h>
#include <esp_heap_caps.h>
#include <cstdio>
#include <cstring>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "Z2S_ESPUI.h"
#include "z2s_lua_engine.h"
#include "z2s_lua_library.h"
#include "z2s_lua_scripts.h"
#include "src/tft/tft_scripts.h"
#include "z2s_lua_settings.h"
#include "z2s_lua_storage.h"
#include "z2s_channel_snapshot.h"
#include "z2s_tls_verify.h"
#include "z2s_secrets.h"
#include "z2s_secrets_core.h"
#include "z2s_web_assets.h"

namespace {

/*****************************************************************************/
// Static GUI IDs, Style Literals & State (0 Arduino String, 0 runtime DRAM)
/*****************************************************************************/

constexpr uint32_t LUA_GUI_REFRESH_MS = 1000;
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

// The script list and the editor: web/lua_library.js builds them in this box.
// data-keep: index.html doesn't put the empty box back after a reconnect.
static const char LUA_EDITOR_HTML[] PROGMEM =
    "<div id='lua-lib' data-keep='1'>Loading the script library...</div>";

uint16_t s_tab_lua            = Control::noParent;
uint16_t s_lbl_safemode       = Control::noParent;
uint16_t s_btn_clear_safemode = Control::noParent;
uint16_t s_lbl_telemetry      = Control::noParent;
uint16_t s_lbl_editor         = Control::noParent;
uint16_t s_btn_reload_fs      = Control::noParent;
uint16_t s_btn_stop_vm        = Control::noParent;
uint16_t s_lbl_console        = Control::noParent;
uint16_t s_btn_clear_console  = Control::noParent;
uint16_t s_lbl_mem            = Control::noParent;  // lean: memory settings card
uint16_t s_num_arena_kb       = Control::noParent;
uint16_t s_num_guard_free_kb  = Control::noParent;
uint16_t s_num_guard_block_kb = Control::noParent;
uint16_t s_btn_mem_save       = Control::noParent;

bool     s_gui_built          = false;
bool     s_routes_registered  = false;
uint32_t s_last_refresh_ms    = 0;

uint32_t s_last_status_hash   = 0;
uint32_t s_last_console_hash  = 0;
bool     s_last_safemode_ui   = false;
uint16_t s_sw_autostart       = Control::noParent;
bool     s_last_autostart_ui  = true;

// Dedicated PSRAM buffer for /api/lua/script HTTP POST (allocated once)
char*             s_http_post_buf = nullptr;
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
StaticSemaphore_t s_post_mtx_buf  = {};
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
// Script library: HTTP helpers (async_tcp task)
/*****************************************************************************/

uint8_t idParam(AsyncWebServerRequest* request) {
  const AsyncWebParameter* p = request->getParam("id");
  const long v = p ? p->value().toInt() : 0;
  return (v >= 0 && v <= 255) ? static_cast<uint8_t>(v) : 255;
}

void sendResult(AsyncWebServerRequest* request, Z2S_LuaLib::Res r) {
  using Res = Z2S_LuaLib::Res;
  int code = 409;
  switch (r) {
    case Res::OK:        code = 200; break;
    case Res::BUSY:
    case Res::NO_MEMORY: code = 503; break;
    case Res::NO_SPACE:  code = 507; break;
    case Res::NOT_FOUND: code = 404; break;
    case Res::BAD_NAME:
    case Res::BAD_SIZE:  code = 400; break;
    case Res::IO_ERROR:
    case Res::DAMAGED:   code = 500; break;
    default: break;
  }
  request->send(code, "text/plain", Z2S_LuaLib::resText(r));
}

// not inlined: the async_tcp stack of a C6 is small, Z2S_LuaStatus isn't
using Z2S_LuaScripts::engineState;
bool scriptRuns() { return engineState() == Z2S_LuaState::RUNNING; }

// one JSON string; dst has room for 2 * cap + 1 bytes
void jsonEscape(const char* src, char* dst, size_t dst_cap) {
  size_t w = 0;
  for (; *src && w + 3 < dst_cap; ++src) {
    const uint8_t c = static_cast<uint8_t>(*src);
    if (c < 0x20) { dst[w++] = ' '; continue; }
    if (c == '"' || c == '\\') dst[w++] = '\\';
    dst[w++] = static_cast<char>(c);
  }
  dst[w] = '\0';
}

void sendScriptList(AsyncWebServerRequest* request) {
  Z2S_LuaLib::Running run;
  if (!Z2S_LuaLib::running(run)) {
    sendResult(request, Z2S_LuaLib::Res::BUSY);
    return;
  }
  constexpr size_t CAP = 940 + Z2S_LuaLib::SLOTS * 200;
  std::unique_ptr<char, decltype(&free)> json(
      static_cast<char*>(z2s_gui_malloc(CAP)), &free);
  if (!json) {
    sendResult(request, Z2S_LuaLib::Res::NO_MEMORY);
    return;
  }
  char*  buf = json.get();
  size_t off = 0;
  auto put = [&](const char* fmt, auto... args) {
    if (off >= CAP) return;
    const int n = snprintf(buf + off, CAP - off, fmt, args...);
    off = (n < 0) ? CAP : off + static_cast<size_t>(n);
  };
  bool runs;
  {
    Z2S_LuaStatus st{};
    Z2S_LuaEngine::instance().getStatus(st);
    char err[2 * sizeof(st.last_error) + 1];
    jsonEscape(st.last_error, err, sizeof(err));
    put("{\"state\":\"%s\",\"error\":\"%s\"", luaStateName(st.state), err);
    runs = st.state == Z2S_LuaState::RUNNING;
    // why a script of a merged set does not run
    if (st.set_note[0]) {
      jsonEscape(st.set_note, err, sizeof(err));
      put(",\"note\":\"%s\"", err);
    }
  }
  put(",\"slots\":%u,\"max\":%u,\"free\":%u,\"reserve\":%u",
      static_cast<unsigned>(Z2S_LuaLib::SLOTS),
      static_cast<unsigned>(Z2S_LuaEngine::maxScriptBytes()),
      static_cast<unsigned>(Z2S_LuaLib::fsFree()),
      static_cast<unsigned>(Z2S_LuaLib::fsReserve()));
#if !Z2S_LUA_LEAN
  put(",\"otherdata\":%u", static_cast<unsigned>(Z2S_LuaStorage::used(0)));
#endif
#if defined(USE_TFT_DISPLAY)
  put(",\"main\":%u,\"back\":%u", static_cast<unsigned>(tftScriptsMain()),
      static_cast<unsigned>(tftScriptsReturnMin()));
#endif
  // size of a running script that is not in the library, 0 = it is (or none)
  put(",\"other\":%u,\"scripts\":[",
      static_cast<unsigned>(run.exists && run.slot == 0 ? run.len : 0));
  bool first = true;
  for (uint8_t i = 1; i <= Z2S_LuaLib::SLOTS; ++i) {
    Z2S_LuaLib::Entry e;
    if (!Z2S_LuaLib::entry(i, e) || !e.used) continue;
    char name[2 * Z2S_LuaLib::NAME_CAP + 1];
    jsonEscape(e.name, name, sizeof(name));
    const bool active = run.exists && run.slot == i;
    put("%s{\"id\":%u,\"name\":\"%s\",\"size\":%u", first ? "" : ",",
        static_cast<unsigned>(i), name, static_cast<unsigned>(e.len));
    if (e.damaged) put(",\"damaged\":1");
    if (active)    put(",\"active\":1");
#if Z2S_LUA_LEAN
    if (e.settings) put(",\"settings\":1");
#else
    if (const size_t n = Z2S_LuaStorage::used(i)) put(",\"data\":%u", static_cast<unsigned>(n));
    // used(): a script that older firmware saved has no mark in its file
    if (e.settings || Z2S_LuaSettings::used(i)) put(",\"settings\":1");
#endif
    // saved without Run: the gateway still runs the version before
    bool newer = active && (e.len != run.len || e.fnv != run.fnv);
    if (Z2S_LuaLib::isMerged(i)) {
      put(",\"merged\":1");
      uint32_t len, fnv;
      if (!Z2S_LuaEngine::instance().startedText(i, len, fnv)) {
        if (runs) put(",\"failed\":1");
      } else if (!active) {
        newer = e.len != len || e.fnv != fnv;
      }
    }
    if (newer) put(",\"newer\":1");
    put("}");
    first = false;
  }
  put("]}");
  if (off >= CAP) {
    request->send(500, "text/plain", "List too long");
    return;
  }
  AsyncWebServerResponse* resp = request->beginResponse(200, "application/json", buf);
  resp->addHeader("Cache-Control", "no-store");
  resp->addHeader("Connection", "close");
  request->send(resp);
}

void handleScriptAction(AsyncWebServerRequest* request) {
  using Res = Z2S_LuaLib::Res;
  Z2S_LuaEngine& engine = Z2S_LuaEngine::instance();
  const AsyncWebParameter* p_do = request->getParam("do");
  const String  what = p_do ? p_do->value() : String();
  const uint8_t slot = idParam(request);
  const String  name = request->hasParam("name") ? request->getParam("name")->value() : String();
  Res r = Res::OK;

  if (what == "run") {
    r = Z2S_LuaScripts::run(slot);
  } else if (what == "merge") {
    r = Z2S_LuaScripts::merge(slot);
  } else if (what == "unmerge") {
    r = Z2S_LuaScripts::unmerge(slot);
  } else if (what == "rename") {
    r = Z2S_LuaLib::rename(slot, name.c_str());
  } else if (what == "copy") {
    uint8_t new_slot = 0;
    r = Z2S_LuaLib::copy(slot, name.c_str(), new_slot);
#if !Z2S_LUA_LEAN
  } else if (what == "cleardata") {
    // what the script stored with z2s.storage; one that runs goes on running
    if (!Z2S_LuaStorage::used(slot))         r = Res::OK;
    else if (!Z2S_LuaStorage::clear(slot))   r = Res::BUSY;
#endif
#if defined(USE_TFT_DISPLAY)
  } else if (what == "main") {
    // the script to go back to, and after how many minutes without a touch
    const long min = request->hasParam("min") ? request->getParam("min")->value().toInt() : 0;
    Z2S_LuaLib::Entry e;
    if (min < 0 || min > TFT_RETURN_MAX_MIN) {
      request->send(400, "text/plain", "0 to 1440 minutes");
      return;
    }
    if (slot && !Z2S_LuaLib::entry(slot, e))  r = Res::BUSY;
    else if (slot && !e.used)                 r = Res::NOT_FOUND;
    else if (!tftScriptsSetMain(slot, static_cast<uint16_t>(min))) r = Res::IO_ERROR;
#endif
  } else if (what == "delete") {
    Z2S_LuaLib::Running run;
    if (!Z2S_LuaLib::running(run)) {
      r = Res::BUSY;
    } else if (slot && Z2S_LuaLib::isMerged(slot)) {
      r = Z2S_LuaScripts::unmerge(slot);               // the others go on
      if (r == Res::OK) r = Z2S_LuaLib::remove(slot);
    } else if (run.exists && run.slot == slot) {
      // the running script: stop it, then forget its library entry
      if (!engine.deleteScriptAndStop()) r = Res::BUSY;
      else if (slot) r = Z2S_LuaLib::remove(slot);
    } else {
      r = slot ? Z2S_LuaLib::remove(slot) : Res::NOT_FOUND;
    }
#if defined(USE_TFT_DISPLAY)
    // its place may go to another script
    if (r == Res::OK && slot && slot == tftScriptsMain()) tftScriptsSetMain(0, 0);
#endif
  } else {
    request->send(400, "text/plain", "Unknown action");
    return;
  }
  sendResult(request, r);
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
  // Lean (internal RAM): no permanent HTTP buffer, POST allocates one on the
  // first body chunk and frees it after the save (Z2S_registerLuaHttpEndpoints())
#if !Z2S_LUA_LEAN
  if (!s_http_post_buf) {
    s_http_post_buf = static_cast<char*>(
        z2s_gui_malloc(Z2S_LuaEngine::maxScriptBytes() + 1));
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

  // 3. Script Library Card (static Flash DROM pointer -> 0 RAM copy)
  s_lbl_editor = ESPUI.addControl(
      Control::Type::Label, "Lua Scripts", LUA_EDITOR_HTML,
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

namespace {

// The user's own CA certificates for z2s.http({verify = true}).
// The body is collected in _tempObject, which the request frees.
void handleCaSave(AsyncWebServerRequest* request) {
  const char* pem = static_cast<const char*>(request->_tempObject);
  const size_t len = request->contentLength();
  size_t count = 0;
  Z2S_CaResult r;
  if (len > Z2S_CA_FILE_MAX) r = Z2S_CaResult::TOO_BIG;
  else if (len && !pem)      r = Z2S_CaResult::NO_MEMORY;
  else                       r = Z2S_caSave(pem ? pem : "", len, &count);

  char msg[96];
  int  code = 400;
  switch (r) {
    case Z2S_CaResult::OK:
      code = 200;
      if (len) snprintf(msg, sizeof(msg), "Saved, certificates: %u", (unsigned)count);
      else     snprintf(msg, sizeof(msg), "Removed");
      break;
    case Z2S_CaResult::TOO_BIG:
      code = 413;
      snprintf(msg, sizeof(msg), "Not saved: longer than %u B", (unsigned)Z2S_CA_FILE_MAX);
      break;
    case Z2S_CaResult::NOT_A_CA:
      snprintf(msg, sizeof(msg), "Not saved: this is not a CA certificate in PEM format");
      break;
    case Z2S_CaResult::NO_MEMORY:
      code = 503;
      snprintf(msg, sizeof(msg), "Not saved: not enough free gateway memory");
      break;
    default:
      code = 500;
      snprintf(msg, sizeof(msg), "Not saved: the file system refused");
      break;
  }
  request->send(code, "text/plain", msg);
}

void handleCaBody(AsyncWebServerRequest* request, uint8_t* data, size_t len,
                  size_t index, size_t total) {
  if (total > Z2S_CA_FILE_MAX) return;                 // answered with 413
  if (index == 0 && !request->_tempObject)
    request->_tempObject = calloc(1, total + 1);
  if (!request->_tempObject || index + len > total) return;
  memcpy(static_cast<char*>(request->_tempObject) + index, data, len);
}

// Stored keys: names and hosts, never a value.
void handleKeyList(AsyncWebServerRequest* request) {
  size_t      len = 0;
  const char* err = nullptr;
  char*       text = Z2S_secretsLoad(len, &err);
  if (err) { request->send(500, "text/plain", err); return; }

  // names and hosts only have characters that JSON takes as they are
  constexpr size_t ITEM = z2s_secrets::NAME_MAX_LEN + z2s_http::HOST_MAX + 24;
  constexpr size_t CAP  = 32 + z2s_secrets::MAX_KEYS * ITEM;
  std::unique_ptr<char[]> json(new (std::nothrow) char[CAP]);
  if (!json) {
    Z2S_wipeFree(text, len);
    request->send(503, "text/plain", "Not enough free gateway memory");
    return;
  }
  size_t n = snprintf(json.get(), CAP, "{\"max\":%u,\"keys\":[", (unsigned)z2s_secrets::MAX_KEYS);
  z2s_secrets::Entry e;
  for (size_t pos = 0; text && n + ITEM + 3 <= CAP && z2s_secrets::entryAt(text, len, pos, e);
       pos += e.line_len) {
    n += snprintf(json.get() + n, CAP - n, "%s{\"name\":\"%.*s\",\"host\":\"%.*s\"}",
                  pos ? "," : "", (int)e.name_len, e.name, (int)e.host_len, e.host);
  }
  snprintf(json.get() + n, CAP - n, "]}");
  Z2S_wipeFree(text, len);
  request->send(200, "application/json", json.get());
}

// Form fields, so that a key is never part of a URL
void handleKeyAction(AsyncWebServerRequest* request) {
  auto field = [&](const char* f) -> const char* {
    const AsyncWebParameter* p = request->getParam(f, true);
    return p ? p->value().c_str() : "";
  };
  const char* what = field("do");
  const char* err;
  if (!strcmp(what, "save"))           err = Z2S_secretSave(field("name"), field("host"), field("value"));
  else if (!strcmp(what, "delete"))    err = Z2S_secretDelete(field("name"));
  else if (!strcmp(what, "deleteall")) err = Z2S_secretDelete(nullptr);
  else                                 err = "unknown action";

  if (!err) { request->send(200, "text/plain", "OK"); return; }
  char msg[120];
  snprintf(msg, sizeof(msg), "Not done: %s", err);
  request->send(400, "text/plain", msg);
}

void sendNoStore(AsyncWebServerRequest* request, const char* json) {
  AsyncWebServerResponse* resp = request->beginResponse(200, "application/json", json);
  resp->addHeader("Cache-Control", "no-store");
  resp->addHeader("Connection", "close");
  request->send(resp);
}

#if !Z2S_LUA_LEAN
/*****************************************************************************/
// Settings of a script (z2s.settings). The browser reads the fields from the
// script's text and builds the form; here are only the values.
/*****************************************************************************/

void handleSettingsGet(AsyncWebServerRequest* request) {
  using Z2S_LuaSettings::Load;
  std::unique_ptr<char, decltype(&free)> json(
      static_cast<char*>(z2s_gui_malloc(Z2S_LuaSettings::MAX_JSON + 1)), &free);
  if (!json) { sendResult(request, Z2S_LuaLib::Res::NO_MEMORY); return; }
  size_t     len = 0;
  const Load r   = Z2S_LuaSettings::load(idParam(request), json.get(), len);
  if (r == Load::FAILED) { sendResult(request, Z2S_LuaLib::Res::BUSY); return; }
  sendNoStore(request, r == Load::OK ? json.get() : "{}");     // damaged: the defaults
}

void handleSettingsBody(AsyncWebServerRequest* request, uint8_t* data, size_t len,
                        size_t index, size_t total) {
  if (total > Z2S_LuaSettings::MAX_JSON) return;       // answered with 413
  if (index == 0 && !request->_tempObject)
    request->_tempObject = calloc(1, total + 1);       // freed with the request
  if (!request->_tempObject || index + len > total) return;
  memcpy(static_cast<char*>(request->_tempObject) + index, data, len);
}

void handleSettingsPost(AsyncWebServerRequest* request) {
  using Z2S_LuaScripts::Applied;
  const uint8_t slot = idParam(request);
  const size_t  len  = request->contentLength();
  const char*   body = static_cast<const char*>(request->_tempObject);
  Z2S_LuaLib::Entry e;
  if (len > Z2S_LuaSettings::MAX_JSON) {
    request->send(413, "text/plain", "Not saved: the values are too long");
    return;
  }
  if (slot < 1 || slot > Z2S_LuaLib::SLOTS) { sendResult(request, Z2S_LuaLib::Res::NOT_FOUND); return; }
  if (!Z2S_LuaLib::entry(slot, e)) { sendResult(request, Z2S_LuaLib::Res::BUSY); return; }
  if (!e.used) { sendResult(request, Z2S_LuaLib::Res::NOT_FOUND); return; }
  {
    JsonDocument doc;
    if (!body || deserializeJson(doc, body, len) || !doc.is<JsonObject>()) {
      request->send(400, "text/plain", "Not saved: this is not a JSON object");
      return;
    }
  }
  const char* err;
  {
    Z2S_LuaSettings::Lock lock;
    err = Z2S_LuaSettings::save(slot, body, len);
  }
  if (err) {
    char msg[96];
    snprintf(msg, sizeof(msg), "Not saved: %s", err);
    request->send(500, "text/plain", msg);
    return;
  }
  const char* msg = "Saved";
  switch (Z2S_LuaScripts::settingsSaved(slot)) {
    case Applied::NOT_RUNNING: msg = "Saved. The script is not running, it uses them from its next start."; break;
    case Applied::LIVE:        msg = "Saved. The running script uses them now."; break;
    case Applied::RESTARTED:   msg = "Saved. The script starts again."; break;
    case Applied::FAILED:      msg = "Saved, but the script did not get them. Restart it."; break;
  }
  request->send(200, "text/plain", msg);
}

#endif

// GET /api/lua/channels: {"channels":[{"ch":3,"kind":1,"style":0,"name":"..."}]},
// kind and style as in z2s_channel_snapshot.h
void handleChannelList(AsyncWebServerRequest* request) {
  constexpr size_t ITEM = 48 + 2 * TFT_NAME_LEN;
  const uint16_t total = Z2S_channelCount(-1);
  const size_t   cap   = 32 + (total + 1) * ITEM;
  std::unique_ptr<char, decltype(&free)> json(static_cast<char*>(z2s_gui_malloc(cap)), &free);
  if (!json) { sendResult(request, Z2S_LuaLib::Res::NO_MEMORY); return; }
  size_t  off = snprintf(json.get(), cap, "{\"channels\":[");
  uint8_t ids[16];
  bool    first = true;
  for (uint16_t from = 0; from < total; from += sizeof(ids)) {
    const uint8_t n = Z2S_listChannels(-1, from, ids, sizeof(ids));
    if (n == 0) break;
    for (uint8_t i = 0; i < n && off + ITEM + 3 <= cap; ++i) {
      TftChSnap s;
      char name[TFT_NAME_LEN], esc[2 * TFT_NAME_LEN + 1];
      if (!Z2S_readChannelSnap(ids[i], s)) continue;
      Z2S_channelSnapName(ids[i], name, sizeof(name));
      jsonEscape(name, esc, sizeof(esc));
      off += snprintf(json.get() + off, cap - off, "%s{\"ch\":%u,\"kind\":%u,\"style\":%u,\"name\":\"%s\"}",
                      first ? "" : ",", ids[i], s.kind, s.style, esc);
      first = false;
    }
  }
  snprintf(json.get() + off, cap - off, "]}");
  sendNoStore(request, json.get());
}

}  // namespace

void Z2S_registerLuaHttpEndpoints() {
  AsyncWebServer* srv = ESPUI.WebServer();
  if (s_routes_registered || !srv) {
    return;
  }

  // GET /api/lua/ca - the own CA certificates (PEM, empty when there are none)
  srv->on("/api/lua/ca", HTTP_GET, [](AsyncWebServerRequest* request) {
    size_t      len = 0;
    const char* err = nullptr;
    char*       pem = Z2S_caLoad(len, &err);
    if (err) request->send(500, "text/plain", err);
    else     request->send(200, "text/plain", pem ? pem : "");   // copies the text
    free(pem);
  });
  // POST /api/lua/ca - replaces them, an empty body removes them
  srv->on("/api/lua/ca", HTTP_POST, handleCaSave, nullptr, handleCaBody);

  // GET /api/lua/keys - names and hosts of the stored keys
  srv->on("/api/lua/keys", HTTP_GET, handleKeyList);
  // POST /api/lua/keys - form: do=save|delete|deleteall, name, host, value
  srv->on("/api/lua/keys", HTTP_POST, handleKeyAction);

#if !Z2S_LUA_LEAN
  // GET /api/lua/settings?id=N - the saved settings of a script, {} = none
  srv->on("/api/lua/settings", HTTP_GET, handleSettingsGet);
  // POST /api/lua/settings?id=N - replaces them; a running script gets them or restarts
  srv->on("/api/lua/settings", HTTP_POST, handleSettingsPost, nullptr, handleSettingsBody);
#endif
  srv->on("/api/lua/channels", HTTP_GET, handleChannelList);

  // The script list and editor of the Lua tab
  srv->on("/lua_library.js", HTTP_GET, [](AsyncWebServerRequest* request) {
    AsyncWebServerResponse* resp = request->beginResponse(
        200, "application/javascript", Z2S_LUA_LIBRARY_JS_GZ, Z2S_LUA_LIBRARY_JS_GZ_LEN);
    resp->addHeader("Content-Encoding", "gzip");
    resp->addHeader("Cache-Control", "no-store");
    resp->addHeader("Connection", "close");
    request->send(resp);
  });

  // GET /api/lua/scripts - the library as JSON
  srv->on("/api/lua/scripts", HTTP_GET, sendScriptList);

  // POST /api/lua/scripts?do=run|merge|unmerge|rename|copy|delete|cleardata|main&id=N[&name=...][&min=M]
  // id=0: the running script while it is not in the library
  srv->on("/api/lua/scripts", HTTP_POST, handleScriptAction);

  // GET /api/lua/script[?id=N] - one script, without an id the running one;
  // sent from a buffer of its size that is freed with the response
  srv->on("/api/lua/script", HTTP_GET, [](AsyncWebServerRequest* request) {
    char*  block = nullptr;
    char*  text  = nullptr;
    size_t len   = 0;
    if (request->hasParam("id")) {
      Z2S_LuaLib::Text t;
      const Z2S_LuaLib::Res r = Z2S_LuaLib::load(idParam(request), t);
      if (r != Z2S_LuaLib::Res::OK) { sendResult(request, r); return; }
      len  = t.size();
      text = t.release(block);
    } else {
      bool oom = false;
      block = text = Z2S_LuaEngine::instance().readStoredScriptAlloc(len, &oom);
      if (oom) { sendResult(request, Z2S_LuaLib::Res::NO_MEMORY); return; }
    }
    std::shared_ptr<char> keep(block, [](char* p) { if (p) heap_caps_free(p); });
    AsyncWebServerResponse* resp = request->beginChunkedResponse(
        "text/plain; charset=utf-8",
        [keep, text, len](uint8_t* buffer, size_t maxLen, size_t index) -> size_t {
          if (index >= len) return 0;
          size_t chunk = (len - index < maxLen) ? (len - index) : maxLen;
          memcpy(buffer, text + index, chunk);
          return chunk;
        });
    resp->addHeader("Cache-Control", "no-store");
    resp->addHeader("Connection", "close");
    request->send(resp);
  });

  // POST /api/lua/script - raw body into the staging buffer, syntax check, save:
  //   (no parameter)       the running script and its library entry, then reload
  //   ?id=N[&run=1]        new text for a library script
  //   ?name=...[&run=1]    a new library script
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
          char msg[48];
          snprintf(msg, sizeof(msg), "Error: script exceeds %u B",
                   static_cast<unsigned>(Z2S_LuaEngine::maxScriptBytes()));
          request->send(413, "text/plain", msg);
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
                        "Empty script");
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
                        "Empty script");
          return;
        }

        // On a C6 the check below stops the running script
        const bool was_running = Z2S_LUA_LEAN && scriptRuns();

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

        using Res = Z2S_LuaLib::Res;
        uint8_t    slot    = idParam(request);
        const bool library = request->hasParam("id") || request->hasParam("name");
        const bool run     = !library || request->hasParam("run");
        Res saved;
        if (!library) {
          saved = Z2S_LuaLib::saveRunning(s_http_post_buf, body_len);
        } else if (request->hasParam("name")) {
          saved = Z2S_LuaLib::add(request->getParam("name")->value().c_str(),
                                  s_http_post_buf, body_len, slot);
        } else {
          saved = Z2S_LuaLib::save(slot, s_http_post_buf, body_len);
        }
#if Z2S_LUA_LEAN
        releasePostBuf();  // before the script is read back
#endif
        Res started = Res::OK;
        if (saved == Res::OK && library && run) started = Z2S_LuaLib::setRunning(slot);
        bool ok = true;
        if (saved == Res::OK && started == Res::OK && run) {
          ok = Z2S_LuaEngine::instance().reloadSavedScript();
        } else if (was_running) {
          Z2S_LuaEngine::instance().requestReloadFromFS();
        }
        xSemaphoreGive(s_post_mtx);

        if (saved != Res::OK) {
          sendResult(request, saved);
          return;
        }
        char reply[200];
        int  code = 200;
        if (started != Res::OK) {
          code = 409;
          snprintf(reply, sizeof(reply), "Saved in the library, but not started: %s",
                   Z2S_LuaLib::resText(started));
        } else if (!ok) {
          code = 503;
          snprintf(reply, sizeof(reply), "Saved, but the Lua engine is busy: "
                                         "click Reload from Flash");
        } else {
          snprintf(reply, sizeof(reply), run ? "Saved & reloading (%u B)" : "Saved (%u B)",
                   static_cast<unsigned>(body_len));
        }
        AsyncWebServerResponse* resp = request->beginResponse(code, "text/plain", reply);
        if (library) resp->addHeader("X-Script-Id", String(slot));
        request->send(resp);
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
          if (total > Z2S_LuaEngine::maxScriptBytes()) {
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
          s_post_overflow = (total > Z2S_LuaEngine::maxScriptBytes());
        }

        if (s_post_overflow ||
            (index + len) > Z2S_LuaEngine::maxScriptBytes()) {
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

  // 3. Telemetry (scoped stack buffers: 1 KB, never overlaps console buffers)
  {
    char err_esc[192];
    escapeHtml(st.last_error[0] ? st.last_error : "none",
               err_esc, sizeof(err_esc));

    char size_line[48];
    if (st.scripts > 1) {
      snprintf(size_line, sizeof(size_line), "Scripts: %u merged, %u B",
               st.scripts, static_cast<unsigned>(st.script_size));
    } else {
      snprintf(size_line, sizeof(size_line), "Script:  %u / %u B",
               static_cast<unsigned>(st.script_size),
               static_cast<unsigned>(Z2S_LuaEngine::maxScriptBytes()));
    }
    char tel_buf[768];
    int tel_len = snprintf(
        tel_buf, sizeof(tel_buf),
        "State:   %s | Autostart: %s\n"
        "%s\n"
#if Z2S_LUA_LEAN
        "Arena:   %u B used | %u B peak | %u B size (largest free: %u B)\n"
#else
        "PSRAM:   %u B used | %u B peak | %u B arena (largest free: %u B)\n"
#endif
        "Events:  %lu processed | %lu dropped | %lu watchdog trips\n"
        "Load:    %lu of %lu instructions | %lu ms\n"
        "Most:    %lu of %lu instructions (%s) | %lu ms (%s)\n"
        "Stack:   %u B min free\n"
        "Error:   %s",
        luaStateName(st.state),
        st.autostart_enabled ? "ON" : "OFF",
        size_line,
        static_cast<unsigned>(st.used_bytes),
        static_cast<unsigned>(st.peak_bytes),
        static_cast<unsigned>(st.arena_bytes),
        static_cast<unsigned>(st.largest_free_block),
        static_cast<unsigned long>(st.events_processed),
        static_cast<unsigned long>(st.events_dropped),
        static_cast<unsigned long>(st.watchdog_trips),
        static_cast<unsigned long>(st.load_instr),
        static_cast<unsigned long>(Z2S_LuaEngine::INIT_MAX_INSTR),
        static_cast<unsigned long>(st.load_ms),
        static_cast<unsigned long>(st.max_instr),
        static_cast<unsigned long>(Z2S_LuaEngine::EVENT_MAX_INSTR),
        st.max_instr_what[0] ? st.max_instr_what : "-",
        static_cast<unsigned long>(st.max_ms),
        st.max_ms_what[0] ? st.max_ms_what : "-",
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