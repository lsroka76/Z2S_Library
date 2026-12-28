#pragma once

// Lua side of z2s.http (z2s_http.cpp does the requests).

#include <Z2S_Lua_Config.h>

#if Z2S_ENABLE_LUA

#include <cstdint>
#include <Z2S_Lua_API.h>

// z2s.http(url | {url, method, headers, body, timeout, json, keep_body, max_body}, [callback])
//   -> id | nil, err
int Z2S_luaHttp(lua_State* L);

// z2s.urlencode(s) -> percent-encoded s
int Z2S_luaUrlencode(lua_State* L);

struct Z2S_HttpResult;

// Lua worker task, inside the event pcall (z2s_lua_engine.cpp): the result
// of request <id> is ready - runs its callback. True if a callback ran.
// *result (from Z2S_httpTake, may be nullptr) is taken over and set to
// nullptr; if a Lua error is thrown before that, the caller still owns it
// and frees it after the pcall.
bool Z2S_luaHttpDispatch(lua_State* L, uint8_t id, Z2S_HttpResult** result);

#endif
