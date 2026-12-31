#pragma once

// Lua side of the gateway link (z2s_link.cpp): z2s.send, z2s.send_fast,
// z2s.on_message.

#include <Z2S_Lua_Config.h>

#if Z2S_ENABLE_LUA

#include <cstdint>
#include <Z2S_Lua_API.h>

// z2s.send(to, name, value [, callback]) -> true | nil, err
int Z2S_luaSend(lua_State* L);

// z2s.send_fast(to, name, value) -> true | nil, err
int Z2S_luaSendFast(lua_State* L);

// z2s.on_message([name,] fn | nil) -> true | false, err
int Z2S_luaOnMessage(lua_State* L);

// setup(), only with Lua switched on
void Z2S_luaLinkBegin();

// loop(), after Z2S_linkLoop(): results the full Lua queue refused
void Z2S_luaLinkLoop();

// Event of the link taken out of its queue: a message or a send result.
// Taken outside Lua (like Z2S_httpTake), nullptr = gone.
struct Z2S_LuaLinkItem;
Z2S_LuaLinkItem* Z2S_luaLinkTake(uint8_t slot);
void Z2S_luaLinkFree(Z2S_LuaLinkItem* item);

// Lua worker task, inside the event pcall. The caller keeps 'item' and
// frees it afterwards. True if a callback ran.
bool Z2S_luaLinkDispatch(lua_State* L, const Z2S_LuaLinkItem* item);

// Lua VM closed: its messages and callbacks are dropped, and other gateways
// are told that nobody listens until the next z2s.on_message().
void Z2S_luaLinkVmClosed();

#endif
