// One simulated gateway: z2s_link.cpp + z2s_lua_link.cpp with real Lua 5.5
// (32-bit numbers like the firmware), real BearSSL and real UDP on 127.0.0.x.
// gateway <last byte of the address> <name> <key or -> <script.lua> <ms>
#include <Arduino.h>
#include <Preferences.h>
#include <lwip/sockets.h>
#include <Z2S_custom_actions_events.h>
#include <fstream>
#include <map>
#include <sstream>
#include "z2s_link.h"
#include "z2s_lua_engine.h"
#include "z2s_lua_link.h"

int g_log_level = 3;
int g_fail_task_create = 0;
HardwareSerialShim Serial;
uint8_t g_mac[6] = {2, 0, 0, 0, 0, 0};
uint32_t g_bind_ip;
char GatewayMDNSLocalName[12];
std::map<std::string, uint32_t> g_hosts;
extern "C" void z2s_lua_write(const char *s, size_t l) { fwrite(s, 1, l, stdout); }

struct Disp { const Z2S_LuaLinkItem *it; };
static int trampoline(lua_State *L) {
  Z2S_luaLinkDispatch(L, ((Disp *)lua_touserdata(L, 1))->it);
  return 0;
}
static int l_refuse(lua_State *L) { Z2S_LuaEngine::instance().refuse = lua_toboolean(L, 1); return 0; }
static int l_setkey(lua_State *L) { lua_pushboolean(L, Z2S_linkSetKey(luaL_optstring(L, 1, nullptr))); return 1; }
static int l_ms(lua_State *L) { lua_pushinteger(L, (lua_Integer)millis()); return 1; }

static bool call(lua_State *L, int n) {
  if (lua_pcall(L, n, 0, 0) == LUA_OK) return true;
  printf("LUA ERROR %s\n", lua_tostring(L, -1)); lua_pop(L, 1);
  return false;
}
static lua_State *newVM(const std::string &src) {
  lua_State *L = luaL_newstate();
  luaL_requiref(L, "_G", luaopen_base, 1); luaL_requiref(L, "string", luaopen_string, 1);
  luaL_requiref(L, "table", luaopen_table, 1); luaL_requiref(L, "math", luaopen_math, 1);
  lua_settop(L, 0);
  static const luaL_Reg f[] = {{"send", Z2S_luaSend}, {"send_fast", Z2S_luaSendFast}, {"on_message", Z2S_luaOnMessage}, {"refuse", l_refuse},
                               {"setkey", l_setkey}, {"ms", l_ms}, {nullptr, nullptr}};
  luaL_newlib(L, f); lua_setglobal(L, "z2s");
  if (luaL_loadstring(L, src.c_str()) != LUA_OK) { printf("LUA ERROR %s\n", lua_tostring(L, -1)); exit(2); }
  call(L, 0);
  return L;
}

int main(int, char **v) {
  setvbuf(stdout, nullptr, _IOLBF, 0);
  g_bind_ip = 0x7F000000u + atoi(v[1]); g_mac[5] = atoi(v[1]);
  snprintf(GatewayMDNSLocalName, sizeof(GatewayMDNSLocalName), "%s", v[2]);
  g_hosts = {{"alpha", htonl(0x7F000015)}, {"beta", htonl(0x7F000016)}, {"gone", htonl(0x7F000063)}};
  if (strcmp(v[3], "-")) Preferences::store()["key"] = v[3];
  std::ifstream in(v[4]); std::stringstream src; src << in.rdbuf();
  Z2S_linkBegin({[](uint32_t, const uint8_t *, const uint8_t *, size_t, uint32_t *) { return z2s_link::Status::NO_CHANNEL; },
                 [](uint16_t, z2s_link::Result, uint32_t) {}});
  Z2S_luaLinkBegin();
  lua_State *L = newVM(src.str());
  const uint32_t end = millis() + atoi(v[5]);
  uint32_t tick = millis();
  while ((int32_t)(end - millis()) > 0) {
    Z2S_linkLoop(); Z2S_luaLinkLoop();
    Z2S_LuaEvent ev;
    while (Z2S_LuaEngine::instance().takeEvent(ev)) {
      Z2S_LuaLinkItem *it = Z2S_luaLinkTake(ev.watch_slot);
      Disp d{it};
      lua_pushcfunction(L, trampoline); lua_pushlightuserdata(L, &d);
      call(L, 1);
      if (lua_gettop(L)) { printf("STACK %d\n", lua_gettop(L)); lua_settop(L, 0); }
      Z2S_luaLinkFree(it);
    }
    if (millis() - tick >= 100) {
      tick += 100;
      if (lua_getglobal(L, "tick") == LUA_TFUNCTION) call(L, 0); else lua_pop(L, 1);
      if (lua_getglobal(L, "reload") == LUA_TBOOLEAN) {          // new VM, like Save & Reload
        lua_close(L); Z2S_luaLinkVmClosed(); L = newVM("again = true " + src.str());
      } else lua_pop(L, 1);
    }
    delay(5);
  }
  lua_close(L); Z2S_luaLinkVmClosed();
  Z2S_LinkStatus st; Z2S_linkGetStatus(st);
  printf("STATUS key=%d open=%d pending=%d sent=%u failed=%u received=%u bad=%u\n", st.has_key, st.open,
         st.pending, st.stats.sent, st.stats.failed, st.stats.received, st.stats.bad);
  Z2S_linkSetKey(nullptr); Z2S_linkLoop();   // frees the link
  return 0;
}
