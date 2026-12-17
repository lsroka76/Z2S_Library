#pragma once

#include "Z2S_Lua_Config.h"

#if Z2S_ENABLE_LUA
extern "C" {
#include "../extras/lua55/lua.h"
#include "../extras/lua55/lauxlib.h"
#include "../extras/lua55/lualib.h"
void z2s_lua_strip_debug_top(lua_State* L);
/* Lazy library tables (Z2S_Lua_Unity.c): functions are looked up in the
 * const luaL_Reg array on first use instead of being copied into RAM. */
void z2s_lua_open_lazy_stdlib(lua_State* L);
void z2s_lua_lazy_newlib(lua_State* L, const luaL_Reg* regs, int nrec);
}
#endif