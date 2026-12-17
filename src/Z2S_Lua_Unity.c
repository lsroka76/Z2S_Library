#include "Z2S_Lua_Config.h"

#if Z2S_ENABLE_LUA

#include "../extras/lua55/lprefix.h"

#include <assert.h>
#include <ctype.h>
#include <errno.h>
#include <float.h>
#include <limits.h>
#include <math.h>
#include <setjmp.h>
#include <signal.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define LUA_CORE
#define LUA_LIB

/* Limit nested C calls / parser levels so a script hits a catchable
 * "C stack overflow" error long before the worker task's real stack
 * (TASK_STACK_BYTES in z2s_lua_engine.h) is exhausted. Default is 200,
 * which needs far more than the task stack. Check "Stack" in the Lua
 * telemetry after stress tests and tune together with TASK_STACK_BYTES. */
#ifndef LUAI_MAXCCALLS
  #define LUAI_MAXCCALLS 32
#endif
#include "../extras/lua55/luaconf.h"

/* Internal VM symbols become static for cross-file inlining & Flash savings */
#undef LUAI_FUNC
#undef LUAI_DDEC
#undef LUAI_DDEF
#define LUAI_FUNC static
#define LUAI_DDEC(def) /* empty */
#define LUAI_DDEF static

/* Core VM (official onelua.c topological order — do not reorder) */
#include "../extras/lua55/lzio.c"
#include "../extras/lua55/lctype.c"
#include "../extras/lua55/lopcodes.c"
#include "../extras/lua55/lmem.c"
#include "../extras/lua55/lundump.c"
#include "../extras/lua55/ldump.c"
#include "../extras/lua55/lstate.c"
#include "../extras/lua55/lgc.c"
#include "../extras/lua55/llex.c"
#include "../extras/lua55/lcode.c"
#include "../extras/lua55/lparser.c"
#include "../extras/lua55/ldebug.c"
#include "../extras/lua55/lfunc.c"
#include "../extras/lua55/lobject.c"
#include "../extras/lua55/ltm.c"
#include "../extras/lua55/lstring.c"
#include "../extras/lua55/ltable.c"
#include "../extras/lua55/ldo.c"
#include "../extras/lua55/lvm.c"
#include "../extras/lua55/lapi.c"

/* Auxiliary library */
#include "../extras/lua55/lauxlib.c"

/* Safe standard libraries only (no io, os, debug, package, linit) */
#include "../extras/lua55/lbaselib.c"
#include "../extras/lua55/lmathlib.c"
#include "../extras/lua55/lstrlib.c"
#include "../extras/lua55/ltablib.c"

/* ---------------------------------------------------------------------------
 * Lazy (read-only) library tables. Needs the static luaL_Reg arrays and
 * helpers of the stdlib files above, so it lives in this unity file.
 *
 * Stock Lua copies every library function into a RAM hash table: one node
 * plus one interned name string per function (~60 B each, ~5 KB for base,
 * table, string, math and z2s). Here a library is an almost empty table
 * whose metatable has an __index C function that looks the name up in the
 * library's const luaL_Reg array (in flash) and returns a light C function,
 * which costs no heap. Only values that need state (math.random/randomseed,
 * the math constants, z2s.GATEWAY) are stored in the table itself.
 *
 * Visible differences: pairs(string) / pairs(_G) do not list the built-in
 * functions, and the metatables of _G and the library tables are protected
 * (setmetatable on them raises an error). Assigning a field (string.foo = f)
 * still works and wins over the built-in name.
 * ------------------------------------------------------------------------- */

static int z2s_lazy_index(lua_State *L) {
  const luaL_Reg *r = (const luaL_Reg *)lua_touserdata(L, lua_upvalueindex(1));
  size_t len;
  const char *k;
  if (lua_type(L, 2) != LUA_TSTRING) return 0;
  k = lua_tolstring(L, 2, &len);
  for (; r->name != NULL; r++) {
    if (r->func != NULL && r->name[0] == k[0] &&
        strlen(r->name) == len && memcmp(r->name, k, len) == 0) {
      lua_pushcfunction(L, r->func);
      return 1;
    }
  }
  return 0;
}

/* Sets a protected metatable {__index = lookup in regs} on the table on top. */
static void z2s_lazy_attach(lua_State *L, const luaL_Reg *regs) {
  lua_createtable(L, 0, 2);
  lua_pushlightuserdata(L, (void *)regs);
  lua_pushcclosure(L, z2s_lazy_index, 1);
  lua_setfield(L, -2, "__index");
  lua_pushboolean(L, 0);
  lua_setfield(L, -2, "__metatable");
  lua_setmetatable(L, -2);
}

/* Only these base functions are reachable (no dofile, loadfile, load,
 * collectgarbage: same sandbox as before). */
static const luaL_Reg z2s_base_safe[] = {
  {"assert", luaB_assert},       {"error", luaB_error},
  {"getmetatable", luaB_getmetatable}, {"ipairs", luaB_ipairs},
  {"next", luaB_next},           {"pairs", luaB_pairs},
  {"pcall", luaB_pcall},         {"print", luaB_print},
  {"warn", luaB_warn},           {"rawequal", luaB_rawequal},
  {"rawlen", luaB_rawlen},       {"rawget", luaB_rawget},
  {"rawset", luaB_rawset},       {"select", luaB_select},
  {"setmetatable", luaB_setmetatable}, {"tonumber", luaB_tonumber},
  {"tostring", luaB_tostring},   {"type", luaB_type},
  {"xpcall", luaB_xpcall},
  {NULL, NULL}
};

/* Creates a lazy library table from regs and leaves it on the stack. */
void z2s_lua_lazy_newlib(lua_State *L, const luaL_Reg *regs, int nrec) {
  lua_createtable(L, 0, nrec);
  z2s_lazy_attach(L, regs);
}

/* Replaces openSafeStdlib(): base (safe subset), table, string, math. */
void z2s_lua_open_lazy_stdlib(lua_State *L) {
  /* _G: _G and _VERSION stored, the rest looked up */
  lua_pushglobaltable(L);
  lua_pushvalue(L, -1);
  lua_setfield(L, -2, LUA_GNAME);
  lua_pushliteral(L, LUA_VERSION);
  lua_setfield(L, -2, "_VERSION");
  z2s_lazy_attach(L, z2s_base_safe);
  lua_pop(L, 1);

  z2s_lua_lazy_newlib(L, tab_funcs, 0);
  lua_setglobal(L, LUA_TABLIBNAME);

  z2s_lua_lazy_newlib(L, strlib, 0);
  createmetatable(L);            /* string metatable, __index = string */
  lua_setglobal(L, LUA_STRLIBNAME);

  z2s_lua_lazy_newlib(L, mathlib, 6);
  lua_pushnumber(L, PI);                     lua_setfield(L, -2, "pi");
  lua_pushnumber(L, (lua_Number)HUGE_VAL);   lua_setfield(L, -2, "huge");
  lua_pushinteger(L, LUA_MAXINTEGER);        lua_setfield(L, -2, "maxinteger");
  lua_pushinteger(L, LUA_MININTEGER);        lua_setfield(L, -2, "mininteger");
  setrandfunc(L);                /* random, randomseed with shared state */
  lua_setglobal(L, LUA_MATHLIBNAME);
}

/* Drops line info, local names and upvalue names of the Lua function on top
 * of the stack (and all nested functions), the same data lua_dump(strip=1)
 * leaves out. Used for the built-in prelude: about 4 KB less VM heap. Error
 * messages raised inside the stripped code show "?" instead of a line. */
static void z2s_strip_proto(lua_State *L, Proto *p) {
  int i;
  if (p->flag & PF_FIXED) return;
  luaM_freearray(L, p->lineinfo, cast_sizet(p->sizelineinfo));
  p->lineinfo = NULL; p->sizelineinfo = 0;
  luaM_freearray(L, p->abslineinfo, cast_sizet(p->sizeabslineinfo));
  p->abslineinfo = NULL; p->sizeabslineinfo = 0;
  luaM_freearray(L, p->locvars, cast_sizet(p->sizelocvars));
  p->locvars = NULL; p->sizelocvars = 0;
  for (i = 0; i < p->sizeupvalues; i++) p->upvalues[i].name = NULL;
  for (i = 0; i < p->sizep; i++) z2s_strip_proto(L, p->p[i]);
}

void z2s_lua_strip_debug_top(lua_State *L) {
  const TValue *o = s2v(L->top.p - 1);
  if (ttisLclosure(o)) z2s_strip_proto(L, clLvalue(o)->p);
}

#else
/* Prevent empty translation unit warning while emitting 0 bytes */
typedef int z2s_lua_disabled_stub_t;
#endif