#pragma once
// Lua on the simulator: the real z2s_lua_tft.cpp, tft_pages.cpp, prelude and
// Lua 5.5 (32-bit, as on the gateway); the rest of z2s.* is faked in
// sim_lua.cpp and lua/host.lua.
bool simLuaLoad(const char* path);                       // host.lua + script, then "script_started"
void simLuaEvent(const char* evt, int ch = 254);         // a gateway / channel event
void simLuaSet(const char* global, const char* value);   // host.lua settings, e.g. "http_fail"
void simLuaRunHttp();                                    // answers the waiting requests
void simLuaTaps();                                       // delivers taps (called from run())
int  simLuaErrors();                                     // error lines printed so far
