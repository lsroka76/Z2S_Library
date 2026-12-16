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