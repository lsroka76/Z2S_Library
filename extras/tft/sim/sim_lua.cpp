// Lua host for the TFT simulator, see sim_lua.h. Prints the VM instructions
// of every event: the gateway (S3) stops an event after 100,000 and the top level
// after 200,000.
#include "sim_lua.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>

#include "z2s_lua_tft.h"
#include "z2s_lua_timers.h"
#include "z2s_lua_prelude.h"
#include "tft_pages.h"
#include "tft_z2s_bridge.h"
#include "tft_lua.h"
#include "tft_driver.h"

extern uint32_t tftSimUptimeS();

extern "C" void z2s_lua_write(const char* s, size_t l) { fwrite(s, 1, l, stdout); }

static lua_State*          L = nullptr;
static std::deque<uint8_t> s_taps;
static int                 s_errors = 0;
static long                s_instr = 0;
static constexpr int       STEP = 50;

bool tftSimPostTapEvent(uint8_t slot) { s_taps.push_back(slot); return true; }

static void hook(lua_State*, lua_Debug*) { s_instr += STEP; }

static bool call(int nargs, const char* what, long limit) {
  s_instr = 0;
  lua_sethook(L, hook, LUA_MASKCOUNT, STEP);
  const int rc = lua_pcall(L, nargs, 0, 0);
  lua_sethook(L, nullptr, 0, 0);
  if (rc != LUA_OK) {
    printf("  LUA ERROR in %s: %s\n", what, lua_tostring(L, -1));
    lua_pop(L, 1);
    s_errors++;
  }
  printf("  %-16s %6ld instructions%s\n", what, s_instr, s_instr > limit ? "  OVER THE LIMIT" : "");
  if (s_instr > limit) s_errors++;
  return rc == LUA_OK;
}

std::string g_lua_printed;                            // all lines, for checks
static int l_print(lua_State* s) {
  std::string line;
  for (int i = 1; i <= lua_gettop(s); ++i) {
    line += (i > 1 ? "\t" : "");
    line += luaL_tolstring(s, i, nullptr);
    lua_pop(s, 1);
  }
  printf("  print: %s\n", line.c_str());
  g_lua_printed += line + "\n";
  if (line.rfind("[ERR", 0) == 0) s_errors++;
  return 0;
}
static int l_uptime(lua_State* s) { lua_pushinteger(s, tftSimUptimeS()); return 1; }

static int l_get(lua_State* s) {
  TftChSnap c;
  if (!tftBridgeReadChannel(luaL_checkinteger(s, 1), c)) return 0;
  const char* f = luaL_optstring(s, 2, "");
  if (!strcmp(f, "humi"))     lua_pushnumber(s, c.v[1]);
  else if (!strcmp(f, "setpoint")) lua_pushnumber(s, c.ctl_set);
  else if (!strcmp(f, "temperature")) lua_pushnumber(s, c.v[0]);
  else if (!strcmp(f, "enabled"))  lua_pushboolean(s, c.ctl_on);
  else if (f[0])              return luaL_error(s, "field '%s' is not in the simulator", f);
  else if (c.v_valid & 1U)    lua_pushnumber(s, c.v[0]);
  else                        lua_pushboolean(s, c.on);
  return 1;
}
static int l_action(lua_State* s) {
  TftUiCommand c = {};
  c.channel_id = luaL_checkinteger(s, 1);
  c.action = TFT_ACT_TOGGLE;                       // the only one the examples use
  tftBridgeExecute(c);
  simLuaEvent("change", c.channel_id);
  lua_pushboolean(s, 1);
  return 1;
}

static int setLevel(lua_State* s) {
  TftUiCommand c = {};
  c.channel_id = luaL_checkinteger(s, 1);
  c.action = TFT_ACT_SET_VALUE;
  c.value = luaL_checkinteger(s, 2);
  tftBridgeExecute(c);
  lua_pushboolean(s, 1);
  return 1;
}

static bool runFile(const char* path, long limit) {
  if (luaL_loadfile(L, path) != LUA_OK) {
    printf("  %s\n", lua_tostring(L, -1));
    lua_pop(L, 1);
    s_errors++;
    return false;
  }
  return call(0, "top level", limit);
}

bool simLuaLoad(const char* path) {
  printf("\n%s\n", path);
  if (L) { Z2S_luaTftVmClosed(); Z2S_luaTimersVmClosed(); lua_close(L); }
  Z2S_luaTftClearPages();
  s_taps.clear();
  L = luaL_newstate();
  luaL_requiref(L, "_G", luaopen_base, 1);
  luaL_requiref(L, "string", luaopen_string, 1);
  luaL_requiref(L, "table", luaopen_table, 1);
  luaL_requiref(L, "math", luaopen_math, 1);
  lua_settop(L, 0);
  static const luaL_Reg FN[] = {
    {"tft_page", Z2S_luaTftPage}, {"tft_set", Z2S_luaTftSet}, {"tft_show", Z2S_luaTftShow},
    {"tft_title", Z2S_luaTftTitle}, {"tft_text_width", Z2S_luaTftTextWidth}, {"tft_size", Z2S_luaTftSize},
    {"tft_brightness", Z2S_luaTftBrightness},
    {"on_double_tap", Z2S_luaOnDoubleTap}, {"on_swipe", Z2S_luaOnSwipe}, {"on_set", Z2S_luaOnSet}, {"set_brightness", setLevel},
    {"after", Z2S_luaAfter}, {"cancel", Z2S_luaCancel},
    {"on_tap", Z2S_luaOnTap}, {"uptime_s", l_uptime}, {"get", l_get}, {"action", l_action},
    {nullptr, nullptr}};
  luaL_newlib(L, FN);
  lua_setglobal(L, "z2s");
  lua_pushcfunction(L, l_print);
  lua_setglobal(L, "print");
  const char* host = getenv("SIM_LUA_HOST") ? getenv("SIM_LUA_HOST") : "lua/host.lua";
  if (luaL_dofile(L, host) != LUA_OK) { printf("%s\n", lua_tostring(L, -1)); exit(1); }
  if (luaL_dostring(L, Z2S_LUA_PRELUDE) != LUA_OK) { printf("%s\n", lua_tostring(L, -1)); exit(1); }
  if (!runFile(path, 200000)) return false;
  simLuaEvent("script_started");
  return true;
}

void simLuaEvent(const char* evt, int ch) {
  if (!L) return;
  lua_getglobal(L, "z2s");
  lua_getfield(L, -1, "_dispatch");
  lua_remove(L, -2);
  lua_pushinteger(L, ch);
  lua_pushstring(L, evt);
  call(2, evt, 100000);
}

void simLuaSet(const char* global, const char* value) {
  lua_pushstring(L, value);
  lua_setglobal(L, global);
}

void simLuaRunHttp() {
  for (;;) {
    lua_getglobal(L, "sim_http_next");
    if (lua_pcall(L, 0, 2, 0) != LUA_OK || !lua_isfunction(L, -2)) { lua_pop(L, lua_gettop(L)); return; }
    call(1, "http callback", 100000);
  }
}

static int tapCall(lua_State* s) {
  Z2S_luaTftTapDispatch(s, static_cast<uint8_t>(lua_tointeger(s, 1)));
  return 0;
}
void simLuaTaps() {
  while (L && !s_taps.empty()) {
    const uint8_t slot = s_taps.front();
    s_taps.pop_front();
    lua_pushcfunction(L, tapCall);
    lua_pushinteger(L, slot);
    call(1, "touch", 100000);
  }
  int ref;
  while (L && Z2S_luaTimerTake(ref)) {
    lua_pushcfunction(L, Z2S_luaTimerCall);
    lua_pushlightuserdata(L, &ref);
    call(1, "z2s.after", 100000);
  }
}

int simLuaErrors() { return s_errors; }

void Z2S_luaScriptName(uint8_t, char* out, size_t cap) { snprintf(out, cap, "another script"); }
