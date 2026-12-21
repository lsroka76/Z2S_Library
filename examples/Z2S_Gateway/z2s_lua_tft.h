#pragma once

// Lua side of the script-filled TFT pages (src/tft/tft_pages.h stores them,
// src/tft/tft_ui_lpage.cpp draws them). Without a TFT the functions exist but
// do nothing and return false, so one script runs on every gateway.

#include <Z2S_Lua_Config.h>

#if Z2S_ENABLE_LUA

#include <cstdint>
#include <Z2S_Lua_API.h>

// z2s.tft_page(page, {title=, blocks={{id=, type=, at={col,row,w,h}, ...}}})
//   -> true | false, err       z2s.tft_page(page) clears the page
int Z2S_luaTftPage(lua_State* L);

// z2s.tft_set(page, id, {field = value, ...}) -> true | false, err
//   Changes only the fields given; false clears a field.
int Z2S_luaTftSet(lua_State* L);

// z2s.tft_show(page [, wake]) -> true | false, err
int Z2S_luaTftShow(lua_State* L);

// z2s.on_tap([page,] fn | nil) -> bool     fn(page, id, item, hold)
int Z2S_luaOnTap(lua_State* L);

// Lua worker task, inside the event pcall: runs the tap handler for the tap
// waiting in <slot>. True if a handler ran.
bool Z2S_luaTftTapDispatch(lua_State* L, uint8_t slot);

void Z2S_luaTftVmClosed();     // no more taps for this VM
void Z2S_luaTftClearPages();   // new script, or the script was deleted

#endif  // Z2S_ENABLE_LUA
