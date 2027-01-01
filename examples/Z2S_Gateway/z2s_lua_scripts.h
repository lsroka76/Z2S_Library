#pragma once

// Starts and stops scripts of the library: what Z2S_LuaLib notes in its files and
// what Z2S_LuaEngine has to do for it, in one call. For the Lua tab (async_tcp
// task) and the display (loopTask). Blocks while the script is written to flash.

#include <Z2S_Lua_Config.h>

#if Z2S_ENABLE_LUA

#include "z2s_lua_engine.h"
#include "z2s_lua_library.h"

namespace Z2S_LuaScripts {

Z2S_LuaState engineState();

Z2S_LuaLib::Res run(uint8_t slot);       // only this one, or its whole set again
Z2S_LuaLib::Res merge(uint8_t slot);     // next to the running one(s)
Z2S_LuaLib::Res unmerge(uint8_t slot);   // the others start again without it

}  // namespace Z2S_LuaScripts

#endif  // Z2S_ENABLE_LUA
