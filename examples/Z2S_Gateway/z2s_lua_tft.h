#pragma once

// Lua side of the script-filled TFT pages (src/tft/tft_pages.h stores them,
// src/tft/tft_ui_lpage.cpp draws them). Without a TFT the functions exist but
// do nothing and return false, so one script runs on every gateway.

#include <Z2S_Lua_Config.h>

#if Z2S_ENABLE_LUA

#include <cstddef>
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

// z2s.on_tap([page,] fn | nil) -> bool     fn(page, id, item, hold, column | date)
int Z2S_luaOnTap(lua_State* L);
// z2s.on_double_tap([page,] fn | nil) -> bool     fn(page, id, item, column | date)
int Z2S_luaOnDoubleTap(lua_State* L);
// z2s.on_swipe([page,] fn | nil) -> bool          fn(page, "left" | "right" | "up" | "down", id)
int Z2S_luaOnSwipe(lua_State* L);
// z2s.on_set([page, [id,]] fn | nil) -> bool      fn(value, id, page): knob, slider, button
int Z2S_luaOnSet(lua_State* L);

// z2s.tft_title(page, title [, color]) -> true | false, err    top bar only
int Z2S_luaTftTitle(lua_State* L);

// z2s.tft_text_width(text [, size [, "mono"]]) -> pixels       0 without a display
int Z2S_luaTftTextWidth(lua_State* L);

// z2s.tft_size(page [, id]) -> width, height in pixels      0, 0 without a display
int Z2S_luaTftSize(lua_State* L);

// z2s.tft_brightness({active=, dimmed=, clock=}) -> true | false, err
//   % for the three states of the backlight until the script ends; false = as in
//   the display settings again, z2s.tft_brightness() = all three.
int Z2S_luaTftBrightness(lua_State* L);

// Lua worker task, inside the event pcall: runs the handler for the touch
// waiting in <slot>. True if a handler ran.
bool Z2S_luaTftTapDispatch(lua_State* L, uint8_t slot);

// A merged script (Merge & Run): puts its own page and touch functions into the
// table on top of the stack. <owner> 1.. = the script; the first one is 0 and
// uses the plain functions. A page belongs to the script that filled it.
void Z2S_luaTftAddOwned(lua_State* L, uint8_t owner);
// name of a script for messages (z2s_lua_engine.cpp; the PC simulator has its own)
void Z2S_luaScriptName(uint8_t owner, char* out, size_t cap);
void Z2S_luaTftForgetOwner(uint8_t owner);   // the script failed: free its pages

void Z2S_luaTftVmClosed();     // no more taps for this VM
void Z2S_luaTftClearPages();   // new script, or the script was deleted

#endif  // Z2S_ENABLE_LUA
