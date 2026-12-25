#pragma once

// z2s.after(ms, fn) and z2s.cancel(id): one-shot timers of the script. Used
// only by the Lua worker task, which runs them between two events.

#include <Z2S_Lua_Config.h>

#if Z2S_ENABLE_LUA

#include <cstdint>
#include <Z2S_Lua_API.h>

// z2s.after(ms, fn) -> id | nil, err      fn() runs once, 50 ms .. 24 h from now
int Z2S_luaAfter(lua_State* L);

// z2s.cancel(id) -> bool                  false = it has run already
int Z2S_luaCancel(lua_State* L);

// Milliseconds until the next timer is due (0 = now), at most <max>
uint32_t Z2S_luaTimerWait(uint32_t max);

// Takes the timer that is due the longest; false = none is due. <ref> must go
// to Z2S_luaTimerCall().
bool Z2S_luaTimerTake(int& ref);

// lua_CFunction for a protected call; its argument is a light userdata that
// points to the ref
int Z2S_luaTimerCall(lua_State* L);

void Z2S_luaTimersVmClosed();

#endif  // Z2S_ENABLE_LUA
