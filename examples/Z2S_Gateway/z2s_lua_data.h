#pragma once

// z2s.json and z2s.storage: Lua values as JSON text, and values that survive a
// restart (kept by z2s_lua_storage.cpp). S3 only: no flash left for it on the C6.

#include <Z2S_Lua_Config.h>

#if Z2S_ENABLE_LUA && !Z2S_LUA_LEAN

#include <cstddef>
#include <Z2S_Lua_API.h>

// z2s.json.encode(v) -> text | nil, err;  z2s.json.decode(text) -> v | nil, err
// z2s.json.array([t]) -> t, written as [...] also when it is empty
// z2s.storage.get(key [, default]);  z2s.storage.set(key, v | nil) -> true | false, err
// z2s.storage.save() -> true
//
// Adds the tables "json" and "storage" to the table on top of the stack.
void Z2S_luaAddDataLibs(lua_State* L);

#endif
