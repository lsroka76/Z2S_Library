#include <Arduino.h>
#include <LittleFS.h>
#include <esp_task_wdt.h>
#include <map>
#include <set>
#include <string>
#include <vector>
#define private public
#include "z2s_lua_engine.h"
#undef private
#include "z2s_lua_data.h"
#include "z2s_lua_http.h"
#include <Z2S_control/Z2S_local_action_handlers.h>
#include "z2s_lua_link.h"
#include "z2s_lua_tft.h"
#include "z2s_lua_timers.h"
#include "z2s_lua_scripts.h"
#include "z2s_lua_settings.h"
#if defined(USE_TFT_DISPLAY)
#include "src/tft/tft_driver.h"
#include "src/tft/tft_icons.h"
#include "src/tft/tft_lua.h"
#include "src/tft/tft_pages.h"
#endif
#include "z2s_http.h"
#include "z2s_secrets.h"
#include "z2s_task_end.h"
#include <Z2S_custom_actions_events.h>

uint32_t g_now = 1000;
SemaphoreHandle_t saveMutex = nullptr;
static StaticSemaphore_t s_fs_mtx;
bool _restart_scheduled = false;
typedef std::string Str;

static int g_checks = 0;
static Str console() {
  static char b[2048];
  Z2S_LuaEngine::instance().copyConsoleLog(b, sizeof(b));
  return b;
}
#define CHECK(c) do { ++g_checks; if (!(c)) { \
  printf("FAILED line %d: %s\nconsole:\n%s\nlog: %s\nerror: %s\nnote: %s\n", __LINE__, #c, \
         console().c_str(), g_log.c_str(), E()._last_error, E()._set_note); exit(1); } } while (0)

/*****************************************************************************/
// The gateway around the engine
/*****************************************************************************/
static Str g_log;                                  // t("x") of a script adds "x "
static std::set<Str> g_watches;
static Z2S_LuaEngine& E() { return Z2S_LuaEngine::instance(); }

void Z2S_endTask() { throw QueueEmpty(); }
Z2S_HttpResult* Z2S_httpTake(uint8_t) { return nullptr; }
void Z2S_httpFreeResult(Z2S_HttpResult*) {}
void Z2S_httpNewGeneration() {}
bool Z2S_luaHttpDispatch(lua_State*, uint8_t, Z2S_HttpResult**) { return false; }
Z2S_LuaLinkItem* Z2S_luaLinkTake(uint8_t) { return nullptr; }
void Z2S_luaLinkFree(Z2S_LuaLinkItem*) {}
bool Z2S_luaLinkDispatch(lua_State*, const Z2S_LuaLinkItem*) { return false; }
void Z2S_luaLinkVmClosed() {}
void Z2S_luaLinkBegin() {}
void Z2S_secretsFlush() {}

constexpr uint16_t EVT_ON = 7;
const char* Z2S_LuaBridge::eventAlias(uint16_t e) {
  return e == EVT_ON ? "turn_on" : e == Z2S_SUPLA_EVENT_ON_LUA_SCRIPT_STARTED ? "script_started" : nullptr;
}
bool Z2S_LuaBridge::enqueueUnwatchAll() { g_watches.clear(); return true; }
bool Z2S_LuaBridge::flushPendingWatches(TickType_t) { return true; }
void Z2S_LuaBridge::WatchReceiver::handleAction(int, int) {}

static int l_t(lua_State* L) { g_log += Str(luaL_checkstring(L, 1)) + " "; return 0; }
static int l_watch(lua_State* L) {
  g_watches.insert(Str(luaL_checkstring(L, 1)) + ":" + luaL_optstring(L, 2, ""));
  lua_pushboolean(L, 1);
  return 1;
}
static int l_nil(lua_State*) { return 0; }
static const luaL_Reg FUNCS[] = {
  {"t", l_t}, {"watch", l_watch}, {"time", l_nil}, {"sun", l_nil},
  {"after", Z2S_luaAfter}, {"cancel", Z2S_luaCancel},
  {"tft_page", Z2S_luaTftPage}, {"tft_set", Z2S_luaTftSet}, {"tft_brightness", Z2S_luaTftBrightness}, {"on_tap", Z2S_luaOnTap},
  {nullptr, nullptr}};
void Z2S_LuaBridge::registerBindings(lua_State* L) {
  z2s_lua_lazy_newlib(L, FUNCS, 6);
  lua_pushinteger(L, GATEWAY_EVENTS_CHANNEL_NUMBER);
  lua_setfield(L, -2, "GATEWAY");
#if !Z2S_LUA_LEAN
  Z2S_luaAddDataLibs(L);
#endif
  lua_setglobal(L, "z2s");
}

#if defined(USE_TFT_DISPLAY)
// the real z2s_lua_tft.cpp and tft_pages.cpp, without a display
extern const TftIconName TFT_ICON_NAMES[TFT_ICON_NAME_COUNT] = {};
uint32_t tftSimMillis() { return g_now; }
int32_t tftLpTextWidth(const char*, uint8_t, bool) { return 0; }
uint8_t tftConfigPageTemplate(uint8_t) { return TFT_TPL_LUA; }
uint32_t tftLuaUptimeS() { return g_now / 1000; }
void tftRequestWake() {}
static TftBrightness s_bright{TFT_BL_SETTING, TFT_BL_SETTING, TFT_BL_SETTING};
void tftSetBrightness(const TftBrightness& b) { s_bright = b; }
TftBrightness tftGetBrightness() { return s_bright; }
bool tftSimPostTapEvent(uint8_t slot) {
  Z2S_LuaEvent ev{};
  ev.channel = GATEWAY_EVENTS_CHANNEL_NUMBER;
  ev.watch_slot = slot;
  ev.event_id = Z2S_SUPLA_EVENT_ON_TFT_TAP;
  return E().enqueueEvent(ev);
}
static void tap(uint8_t page) {
  TftLpTap t{};
  t.kind = TFT_LP_TAP;
  t.page = page;
  strcpy(t.id, "b");
  CHECK(tftLpPostTap(t));
}
#endif

/*****************************************************************************/
// Driving it
/*****************************************************************************/
namespace Lib = Z2S_LuaLib;
using Res = Lib::Res;
static const Str DIR = "/z2s_gateway/";

static void work() { try { E().workerLoop(); } catch (QueueEmpty&) {} }
static uint8_t put(const Str& name, const Str& text) {
  uint8_t id = 0;
  CHECK(Lib::add(name.c_str(), text.data(), text.size(), id) == Res::OK);
  return id;
}
static void edit(uint8_t id, const Str& text) { CHECK(Lib::save(id, text.data(), text.size()) == Res::OK); }
// the buttons, as in z2s_lua_web_gui.cpp
static void run(uint8_t id) { CHECK(Lib::setRunning(id) == Res::OK && E().reloadSavedScript()); work(); }
static void merge(uint8_t id) { CHECK(Lib::merge(id) == Res::OK && E().startMerged(id)); work(); }
static void unmerge(uint8_t id) { CHECK(Lib::unmerge(id) == Res::OK && E().reloadSavedScript()); work(); }
static void event(uint8_t ch, uint16_t evt = EVT_ON) {
  Z2S_LuaEvent ev{};
  ev.channel = ch; ev.watch_slot = 0; ev.event_id = evt;
  CHECK(E().enqueueEvent(ev));
  work();
}
static Str log() { Str l = g_log; g_log.clear(); return l; }
static bool running() { return E()._state == Z2S_LuaState::RUNNING; }
static int scripts() { Z2S_LuaStatus st{}; E().getStatus(st); return st.scripts; }
static bool note(const char* text) { return Str(E()._set_note).find(text) != Str::npos; }
static bool cached(uint8_t id) { return g_files.count(DIR + Lib::CacheFile(id).name) != 0; }

#if !Z2S_LUA_LEAN
// the Save button of the form
static Z2S_LuaScripts::Applied form(uint8_t id, const Str& json) {
  CHECK(!Z2S_LuaSettings::save(id, json.data(), json.size()));
  const auto r = Z2S_LuaScripts::settingsSaved(id);
  work();
  return r;
}
static bool error(const char* text) {
  return E()._state == Z2S_LuaState::ERROR && Str(E()._last_error).find(text) != Str::npos;
}

static void settingsTests() {
  using Z2S_LuaScripts::Applied;
  namespace Set = Z2S_LuaSettings;
  CHECK(Lib::deleteRunning());
  const Str fields = R"(
    local cfg = z2s.settings{
      { id="relay", type="channel", label="Holiday relay" },
      { id="rooms", type="channels", label="Thermostats", kind="thermostat" },
      { id="temp", type="number", label="Temperature", min=5, max=30, default=16, tft=true },
      { id="keep", type="switch", default=true },
      { id="name", type="text" },
      { id="from", type="time", default="22:00" },
      { id="lamp", type="channel", optional=true },
    }
    local function show() z2s.t(NAME .. cfg.relay .. "/" .. table.concat(cfg.rooms, "+") .. "/" .. cfg.temp .. "/" ..
      tostring(cfg.keep) .. "/" .. cfg.name .. "/" .. cfg.from .. "/" .. tostring(cfg.lamp)) end
    show()
    z2s.on(5, "turn_on", show)
  )";
  const Str live = "z2s.on_setting(function(id, v) z2s.t(id .. '=' .. (type(v) == 'table' and #v or tostring(v)) .. "
                   "(' ' .. tostring(v == cfg[id])):sub(1, 2)) if id == 'temp' and v == 9 then error('nine') end end)";
  const uint8_t a = put("Form", "NAME = 'f' " + fields);
  Str l = fields;
  l.replace(l.find("local cfg"), 9, "cfg");
  const uint8_t b = put("Live", "NAME = 'l' " + l + live);
  Lib::Entry e;
  CHECK(Lib::entry(a, e) && e.settings);
#if defined(USE_TFT_DISPLAY)
  CHECK(e.tft);                                 // "temp" is for the display
  const uint8_t w = put("Web only", "z2s.settings{ {id='a', type='number', default=1} } z2s.tft_page(1, {})");
  CHECK(Lib::entry(w, e) && e.settings && !e.tft && Lib::remove(w) == Res::OK);
#endif

  // nothing chosen yet: the script says what is missing
  log();
  run(a);
  CHECK(error("click Settings and set: Holiday relay, Thermostats") && log().empty() && g_watches.empty());
  // saving starts it
  CHECK(form(a, R"({"relay":3,"rooms":[],"temp":16})") == Applied::RESTARTED && error("set: Thermostats"));
  CHECK(form(a, R"({"relay":3,"rooms":[7,8],"temp":21.5,"keep":false,"name":"\u017c","from":"06:30","lamp":0})")
        == Applied::RESTARTED);
  CHECK(running() && log() == "f3/7+8/21.5/false/\u017c/06:30/0 ");
  // without on_setting: a restart
  CHECK(form(a, R"({"relay":3,"rooms":[7]})") == Applied::RESTARTED);
  CHECK(log() == "f3/7/16/true//22:00/nil ");

  // values that don't fit (any more), and a damaged file: the defaults
  CHECK(form(a, R"({"relay":3,"rooms":[7],"temp":31,"keep":1,"from":"24:00","lamp":"x","old":5})") == Applied::RESTARTED);
  CHECK(log() == "f3/7/16/true//22:00/nil " && console().find("temp: the saved value doesn't fit") != Str::npos);
  CHECK(form(a, R"({"relay":254,"rooms":[7,"8"]})") == Applied::RESTARTED && error("set: Holiday relay, Thermostats"));
  CHECK(form(a, R"([1,2])") == Applied::RESTARTED && error("set: Holiday relay"));
  CHECK(form(a, R"({"relay":3)") == Applied::RESTARTED && error("set: Holiday relay"));
  g_files[DIR + "lua_cf_0" + std::to_string(a) + ".z2s"].back() ^= 1;
  run(a);
  CHECK(error("set: Holiday relay"));

  // the script's text changes: the values stay
  form(a, R"({"relay":3,"rooms":[7],"temp":20})");
  log();
  edit(a, "NAME = 'F' " + fields);
  run(a);
  CHECK(log() == "F3/7/20/true//22:00/nil ");

  // two scripts, each with its own; one gets new values while both run
  CHECK(form(b, R"({"relay":4,"rooms":[9],"temp":20})") == Applied::NOT_RUNNING);
  merge(b);
  CHECK(running() && scripts() == 2 && log() == "l4/9/20/true//22:00/nil ");
  CHECK(Set::live(b) && !Set::live(a) && Set::used(a));
  CHECK(form(b, R"({"relay":4,"rooms":[9,10],"temp":22,"lamp":1})") == Applied::LIVE);
  CHECK(log() == "rooms=2 t temp=22 t lamp=1 t ");
  event(5);
  CHECK(log() == "F3/7/20/true//22:00/nil l4/9+10/22/true//22:00/1 ");
  CHECK(form(b, R"({"relay":4,"rooms":[9,10],"temp":22,"lamp":1})") == Applied::LIVE && log().empty());
  // an error in the handler does not stop the next one; empty required fields stay
  CHECK(form(b, R"({"rooms":[],"temp":9})") == Applied::LIVE);
  CHECK(log() == "temp=9 t lamp=nil t " && console().find("[ERR on_setting] Live:") != Str::npos && running());
  // the other one has no handler: both start again
  form(b, R"({"relay":4,"rooms":[9]})");
  log();
  CHECK(form(a, R"({"relay":5,"rooms":[7]})") == Applied::RESTARTED);
  CHECK(log() == "F5/7/16/true//22:00/nil l4/9/16/true//22:00/nil ");
  // a newer text is saved but the older one runs: its fields may be different
  edit(b, "NAME = 'L' " + l + live);
  CHECK(form(b, R"({"relay":6,"rooms":[9]})") == Applied::RESTARTED);
  CHECK(log() == "F5/7/16/true//22:00/nil L6/9/16/true//22:00/nil ");
  // a merged script with something missing is taken out, the others go on
  unmerge(b);
  form(b, "{}");
  log();
  merge(b);
  CHECK(running() && scripts() == 1 && note("Live: click Settings and set: Holiday relay") && !Lib::isMerged(b));
  // stopped by the user: stays stopped
  CHECK(E().stopVM()); work();
  CHECK(form(a, R"({"relay":5,"rooms":[7]})") == Applied::NOT_RUNNING && !running());

  // a copy takes the settings along, a new script in the same place has none
  uint8_t copy = 0;
  CHECK(Lib::copy(a, "Copy", copy) == Res::OK);
  log();
  run(copy);
  CHECK(log() == "F5/7/16/true//22:00/nil ");
  run(b);
  CHECK(Lib::remove(copy) == Res::OK);
  CHECK(put("New", "NAME = 'n' " + fields) == copy);
  run(copy);
  CHECK(error("set: Holiday relay"));
  CHECK(Lib::remove(b) == Res::OK);

  // what the author can get wrong
  const struct { const char* code; const char* err; } BAD[] = {
    {"z2s.settings{{id='1x', type='text'}}", "New:1: settings: field 1: id must be"},
    {"z2s.settings{{id='x', type='colour'}}", "New:1: settings: x: unknown type 'colour'"},
    {"z2s.settings{{id='x'}}", "x: unknown type '?'"},
    {"z2s.settings{{id='x', type='number', max=5, default=6}}", "x: the default doesn't fit"},
    {"z2s.settings{{id='x', type='number', max='5'}}", "x: max must be a number"},
    {"z2s.settings{{id='x', type='text'}, {id='x', type='text'}}", "id 'x' is used twice"},
    {"z2s.settings{'x'}", "field 1 is not a table"},
    {"z2s.settings{}", "1 to 32 fields"},
    {"z2s.settings()", "table expected"},
    {"local f = {{id='x', type='text'}} z2s.settings(f) z2s.settings(f)", "call it only once"},
    {"z2s.on_setting(5)", "function expected"},
  };
  for (const auto& t : BAD) {
    edit(copy, t.code);
    run(copy);
    CHECK(error(t.err));
  }
  edit(copy, "local c = z2s.settings{{id='n', type='number'}, {id='w', type='channels', default={4, 5}}} z2s.t(c.n .. #c.w)");
  log();
  run(copy);
  CHECK(error("set: n"));
  form(copy, R"({"n":-2})");
  CHECK(log() == "-22 ");
  CHECK(Lib::deleteRunning() && Lib::remove(copy) == Res::OK && Lib::remove(a) == Res::OK);
  for (const auto& f : g_files) CHECK(f.first.find("lua_cf_") == Str::npos);
}
#endif

static void tests() {
  saveMutex = &s_fs_mtx;
  g_total = 4 * 1024 * 1024;
  CHECK(E().begin());
  work();
  CHECK(E()._state == Z2S_LuaState::NO_SCRIPT);

  const uint8_t a = put("A", R"(
    count = 0
    z2s.on(1, "turn_on", function() count = count + 1 z2s.t("A" .. count) end)
    function on_event(ch, e) if e == "turn_on" then z2s.t("ea" .. ch) end end
    z2s.on(z2s.GATEWAY, "script_started", function() z2s.t("sa") end)
    _G.holiday = true
  )");
  const uint8_t b = put("B", R"(
    count = (count or 0) + 100
    z2s.on(1, "turn_on", function() count = count + 1 z2s.t("B" .. count .. tostring(holiday)) end)
    function on_event(ch, e) if e == "turn_on" then z2s.t("eb" .. ch) end
                             if e == "script_started" then z2s.t("sb") end end
  )");
  const uint8_t c = put("C", R"(
    z2s.on(2, "turn_on", function() z2s.t(type(count) .. type(on_event) .. _G.type(_G.print)) end)
    z2s.on(1, "turn_on", function() local x = nil; x.y = 1 end)
  )");

  run(a);
  CHECK(running() && scripts() == 1 && log() == "sa ");
  event(1); event(1);
  CHECK(log() == "A1 ea1 A2 ea1 ");

  // merge: S3 goes on counting, a C6 starts both
  merge(b);
  CHECK(running() && scripts() == 2 && cached(b));
  CHECK(log() == (Z2S_LUA_LEAN ? "sa sb " : "sb "));
  event(1);
  CHECK(log() == (Z2S_LUA_LEAN ? "A1 B101true ea1 eb1 " : "A3 B101true ea1 eb1 "));

  // a third one; its error names it and does not stop the others
  merge(c);
  log();
  event(2);
  CHECK(log() == "nilnilfunction ea2 eb2 ");
  event(1);
  CHECK(log() == (Z2S_LUA_LEAN ? "A1 B101true ea1 eb1 " : "A4 B102true ea1 eb1 "));
  CHECK(console().find("C:3:") != Str::npos && running());
  uint32_t len, fnv;
  CHECK(E().startedText(a, len, fnv) && E().startedText(c, len, fnv));

  // without the first one
  unmerge(a);
  CHECK(running() && scripts() == 2 && log() == "sb ");
  event(1);
  CHECK(log() == "B101nil eb1 ");               // "holiday" went with A
  CHECK(!E().startedText(a, len, fnv) && !cached(a));
  merge(a);
  log();
  event(1);
  CHECK(log() == (Z2S_LUA_LEAN ? "B101true A1 eb1 ea1 " : "B102true A1 eb1 ea1 "));

  // gateway restart: all of them, in the same order, from their caches
  E().closeVM();
  CHECK(E().requestReloadFromFS(false, true));
  work();
  CHECK(running() && scripts() == 3 && log() == "sa sb ");
  // Restart of one of them starts all again; Run of another one: only this one
  run(b);
  CHECK(scripts() == 3 && log() == "sa sb ");
  run(put("Other", "z2s.t('o')"));
  CHECK(scripts() == 1 && log() == "o " && !Lib::isMerged(b));
  run(b);
  CHECK(scripts() == 1 && log() == "sb " && !cached(a) && !Lib::isMerged(a));

  // --- scripts that can't be merged ---
  const uint8_t syntax = put("Syntax", "x = = 1");
  const uint8_t fails  = put("Fails", R"(
    z2s.on(1, "turn_on", function() z2s.t("ghost") end)
    z2s.on(9, "turn_on", print)
    error("no")
  )");
  const uint8_t loops  = put("Loops", "while true do end");
  event(1);
  CHECK(log() == "B101nil eb1 ");
  merge(syntax);
  CHECK(running() && scripts() == 1 && note("Syntax:1:") && !Lib::isMerged(b));
  CHECK(log() == (Z2S_LUA_LEAN ? "sb " : "") && E()._last_error[0] == 0);
  event(1);
  CHECK(log() == (Z2S_LUA_LEAN ? "B101nil eb1 " : "B102nil eb1 "));
  merge(fails);                                  // it has run: the others start again
  CHECK(running() && scripts() == 1 && note("Fails:4: no") && log() == "sb ");
  CHECK(!g_watches.count("9:turn_on") && g_watches.count("1:turn_on"));
  event(1);
  CHECK(log() == "B101nil eb1 ");
  merge(loops);
  CHECK(running() && scripts() == 1 && note("Loops: ") && !Lib::isMerged(b) && log() == "sb ");
  merge(c);
  CHECK(running() && scripts() == 2 && !note("Loops"));

  // one of the set is edited and fails: the others run, it stays in the list
  edit(c, "error('later')");
  run(c);
  CHECK(running() && scripts() == 1 && note("C:1: later") && Lib::isMerged(c));
  CHECK(E().startedText(b, len, fnv) && !E().startedText(c, len, fnv));
  // the first one fails: the same
  edit(c, "z2s.t('c')");
  edit(b, "error('first')");
  log();
  run(b);
  CHECK(running() && scripts() == 1 && note("B:1: first") && log() == "c ");
  // all of them fail
  edit(c, "error('all')");
  run(c);
  CHECK(E()._state == Z2S_LuaState::ERROR && scripts() == 0);
  edit(c, "z2s.t('c')");
  unmerge(b);
  CHECK(running() && scripts() == 1 && log() == "c ");
  CHECK(E().stopVM()); work();
  CHECK(E()._state == Z2S_LuaState::STOPPED && scripts() == 0);

  // a single script: error as before, and the whole thing stops
  run(fails);
  CHECK(E()._state == Z2S_LuaState::ERROR && Str(E()._last_error).find("Fails:4: no") != Str::npos);
  CHECK(g_watches.empty());

  // timers of several scripts, and _G
  CHECK(Lib::deleteRunning());
  for (const char* gone : {"A", "B", "C", "Syntax", "Fails", "Loops", "Other"})   // a C6 has 8 places
    for (uint8_t i = 1; i <= Lib::SLOTS; ++i) {
      Lib::Entry e;
      if (Lib::entry(i, e) && e.used && !strcmp(e.name, gone)) CHECK(Lib::remove(i) == Res::OK);
    }
  const uint8_t t1 = put("T1", "z2s.after(1000, function() z2s.t('t1' .. tostring(v)) v = 1 end)");
  const uint8_t t2 = put("T2", R"(
    v = 'x'
    _G.v = 'y'                                    -- its own one
    _G.shared = 5
    local n = 0
    for k in pairs(_G) do n = n + 1 end
    z2s.after(1000, function() z2s.t(v .. _G.v .. shared .. tostring(_G.nothing) .. tostring(n > 1)) end)
  )");
  const uint8_t t3 = put("T3", "z2s.on(3, 'turn_on', function() z2s.t(tostring(shared) .. tostring(v)) shared = 6 "
                               "z2s.t(shared .. _G.shared) end)");
  run(t1); merge(t2); merge(t3);
  g_now += 1001;
  for (int i = 0; i < 3; ++i) work();
  CHECK(log() == "t1nil yy5niltrue ");
  event(3);
  CHECK(log() == "5nil 66 ");
  event(3);
  CHECK(log() == "6nil 66 ");

#if !Z2S_LUA_LEAN
  // a script that takes _G for a table, alone: it is one
  const uint8_t raw = put("Raw", R"(
    x = 1
    rawset(_G, "y", 2)
    z2s.t(tostring(rawget(_G, "x")) .. y)
  )");
  run(raw);
  CHECK(running() && log() == "12 ");

  // z2s.storage: each script has its own
  const Str store = "local n = z2s.storage.get('n', 0) + 1 z2s.storage.set('n', n) z2s.t(NAME .. n) "
                    "z2s.on(4, 'turn_on', function() z2s.t(NAME .. z2s.storage.get('n')) end)";
  const uint8_t s1 = put("S1", "NAME = 's' " + store + store), s2 = put("S2", "NAME = 'r' " + store);
  run(s1); merge(s2);
  CHECK(log() == "s1 s2 r1 ");
  event(4);
  CHECK(log() == "s2 s2 r1 ");
  unmerge(s1);
  CHECK(log() == "r2 ");
  merge(s1);
  CHECK(log() == "s3 s4 ");
  run(raw);
  log();
  run(s1);
  CHECK(log() == "s5 s6 ");

  settingsTests();

#if defined(USE_TFT_DISPLAY)
  // a page belongs to the script that filled it, and its taps too
  CHECK(Lib::deleteRunning());
  const Str page = "local function show(p) local ok, e = z2s.tft_page(p, {title = 'x', blocks = {{id = 'b', type = 'text', "
                   "at = {1, 1, 2, 2}, items = {'x'}}}}) z2s.t(tostring(ok) .. (e or '')) end "
                   "z2s.on_tap(function(p) z2s.t(NAME .. p) end) ";
  const uint8_t w1 = put("Weather", "NAME = 'w' " + page + "show(1)");
  const uint8_t w2 = put("Energy", "NAME = 'e' " + page + "show(1) show(2) "
                                   "z2s.t(tostring((select(2, z2s.tft_set(1, 'b', {items = {'y'}}))))) "
                                   "z2s.on_tap(2, function(p) z2s.t('E' .. p) end)");
  const uint8_t w3 = put("Broken", "NAME = 'b' " + page + "show(3) error('x')");
  run(w1); merge(w2);
  CHECK(log() == "true falsepage 1 is used by Weather true page 1 is used by Weather ");
  tap(1); work(); tap(2); work();
  CHECK(log() == "w1 E2 ");
  merge(w3);
  CHECK(running() && scripts() == 2);
  log();
  tap(1); work(); tap(2); work(); tap(3); work();
  CHECK(log() == "w1 E2 w3 ");                  // page 3: nobody's, so the first script's
  unmerge(w1);
  CHECK(log() == "true true nil ");             // now it gets page 1
  for (uint8_t gone : {w1, w3}) CHECK(Lib::remove(gone) == Res::OK);

  // the brightness of a script ends with it, also when it fails
  const uint8_t l1 = put("Light", "z2s.tft_brightness({dimmed = 7})");
  const uint8_t l2 = put("Bad light", "z2s.tft_brightness({active = 50}) error('x')");
  run(l1);
  CHECK(s_bright.dimmed == 7 && s_bright.active == TFT_BL_SETTING);
  run(t3);
  CHECK(s_bright.dimmed == TFT_BL_SETTING);
  merge(l2);
  CHECK(running() && s_bright.active == TFT_BL_SETTING);
  merge(l1);
  CHECK(s_bright.dimmed == 7);
  CHECK(E().stopVM()); work();
  CHECK(s_bright.dimmed == TFT_BL_SETTING);
  unmerge(l1);
  for (uint8_t gone : {l1, l2}) CHECK(Lib::remove(gone) == Res::OK);
  run(t3);
#endif
  // a full library, all merged
  for (int i = 0; i < Lib::SLOTS; ++i) { uint8_t id; if (Lib::add(("m" + std::to_string(i)).c_str(), "x=1", 3, id) != Res::OK) break; }
  run(t3);
  int n = 1;
  for (uint8_t i = 1; i <= Lib::SLOTS; ++i) {
    Lib::Entry e;
    if (Lib::entry(i, e) && e.used && i != t3 && i != raw)
      { merge(i); ++n; CHECK(running() && scripts() == n); }
  }
  CHECK(n == Lib::SLOTS - 1);
#else
  // the arena: two scripts that fit alone but leave no room together
  Str big = "local t = {} for i = 1, 40 do t[i] = string.rep('x', " + std::to_string(sizeof(void*) == 4 ? 220 : 150) + ") .. i end keep = t z2s.t('big')";
  const uint8_t b1 = put("Big 1", big), b2 = put("Big 2", big), b3 = put("Big 3", big);
  run(b1);
  CHECK(running() && log() == "big ");
  for (uint8_t id : {b2, b3, t1, t2, t3}) {
    if (!E()._set_note[0]) merge(id);
  }
  CHECK(running() && E()._set_note[0]);
  CHECK(E()._ctx.used_bytes + Z2S_LuaEngine::MERGE_KEEP_FREE <= E()._ctx.soft_limit_bytes + 1024);
  printf("  note: %s (%u of %u B used, %d scripts)\n", E()._set_note, (unsigned)E()._ctx.used_bytes,
         (unsigned)E()._ctx.soft_limit_bytes, scripts());
#endif
  // deleted: nothing runs
  CHECK(E().deleteScriptAndStop()); work();
  CHECK(E()._state == Z2S_LuaState::NO_SCRIPT && scripts() == 0);
}

int main() {
  tests();
  printf("OK, %d checks\n", g_checks);
  return 0;
}
