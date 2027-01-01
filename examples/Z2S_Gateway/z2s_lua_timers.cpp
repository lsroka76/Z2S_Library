#include "z2s_lua_timers.h"

#if Z2S_ENABLE_LUA

#if defined(TFT_HOST_SIM)
extern uint32_t tftSimMillis();
static uint32_t millis() { return tftSimMillis(); }
#else
#include <Arduino.h>
#endif

namespace {

struct Timer {
  uint32_t id;       // 0 = free
  uint32_t start;    // millis()
  uint32_t ms;
  int      ref;      // the function, in the registry of the VM
};

constexpr uint8_t  MAX_TIMERS = Z2S_LUA_LEAN ? 12 : 32;   // for all scripts that run together
constexpr uint32_t MIN_MS = 50, MAX_MS = 24UL * 60 * 60 * 1000;

Timer    s_timers[MAX_TIMERS] = {};
uint32_t s_last_id = 0;

}  // namespace

int Z2S_luaAfter(lua_State* L) {
  const lua_Number ms = luaL_checknumber(L, 1);
  luaL_argcheck(L, ms >= 0 && ms <= static_cast<lua_Number>(MAX_MS), 1, "0..86400000 ms");
  luaL_checktype(L, 2, LUA_TFUNCTION);
  Timer* t = nullptr;
  for (auto& e : s_timers) if (!e.id) { t = &e; break; }
  if (!t) {
    lua_pushnil(L);
    lua_pushliteral(L, "too many timers");
    return 2;
  }
  lua_settop(L, 2);
  t->ref   = luaL_ref(L, LUA_REGISTRYINDEX);   // raises an error when out of memory
  t->start = millis();
  t->ms    = (ms < MIN_MS) ? MIN_MS : static_cast<uint32_t>(ms);
  s_last_id = (s_last_id % 0x3FFFFFFF) + 1;
  t->id = s_last_id;
  lua_pushinteger(L, static_cast<lua_Integer>(t->id));
  return 1;
}

int Z2S_luaCancel(lua_State* L) {
  bool found = false;
  // nil is fine: cancel(timer) before the first after()
  const lua_Integer id = lua_isnoneornil(L, 1) ? 0 : luaL_checkinteger(L, 1);
  for (auto& e : s_timers) {
    if (!e.id || static_cast<lua_Integer>(e.id) != id) continue;
    luaL_unref(L, LUA_REGISTRYINDEX, e.ref);
    e = Timer();
    found = true;
  }
  lua_pushboolean(L, found);
  return 1;
}

uint32_t Z2S_luaTimerWait(uint32_t max) {
  const uint32_t now = millis();
  for (const auto& e : s_timers) {
    if (!e.id) continue;
    const uint32_t gone = now - e.start;
    const uint32_t left = (gone >= e.ms) ? 0 : e.ms - gone;
    if (left < max) max = left;
  }
  return max;
}

bool Z2S_luaTimerTake(int& ref) {
  const uint32_t now = millis();
  Timer* t = nullptr;
  uint32_t late = 0;
  for (auto& e : s_timers) {
    if (!e.id || now - e.start < e.ms) continue;
    const uint32_t l = now - e.start - e.ms;
    if (t && l <= late) continue;
    t = &e;
    late = l;
  }
  if (!t) return false;
  ref = t->ref;
  *t = Timer();
  return true;
}

int Z2S_luaTimerCall(lua_State* L) {
  const int ref = *static_cast<const int*>(lua_touserdata(L, 1));
  lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
  luaL_unref(L, LUA_REGISTRYINDEX, ref);       // the function may set a new timer
  lua_call(L, 0, 0);
  return 0;
}

void Z2S_luaTimersVmClosed() {
  for (auto& e : s_timers) e = Timer();
}

#endif  // Z2S_ENABLE_LUA
