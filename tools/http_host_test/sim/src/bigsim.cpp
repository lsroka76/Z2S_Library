// Host test of max_body, built like the S3 (CONFIG_SPIRAM): answers of 660 KB
// for json paths, up to 64 KB for r.body. Same set-up as luasim.cpp.
#include <WiFi.h>
#include <esp_heap_caps.h>
#include "z2s_http.h"
#include "z2s_lua_http.h"
#include "z2s_lua_engine.h"
#include "z2s_lua_data.h"
#include <Z2S_custom_actions_events.h>
#include <string>
extern "C" size_t __sanitizer_get_current_allocated_bytes(void);

int g_log_level = 1;
size_t g_fake_free = 200000, g_fake_largest = 100000;
int g_fail_task_create = 0;
WiFiShim WiFi;
HardwareSerialShim Serial;
extern "C" void z2s_lua_write(const char *s, size_t l) { fwrite(s, 1, l, stdout); }

static int g_fail = 0, g_checks = 0;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fail++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

// arena-like allocator with a failure switch
static size_t g_lua_used = 0, g_lua_peak = 0;
static long g_fail_after = -1;   // allocations left before failing, -1 = never
static size_t g_fail_size = 0;   // fail blocks this big or bigger (fragmented arena), 0 = off
static void *luaAlloc(void *, void *ptr, size_t osize, size_t nsize) {
  if (nsize == 0) { if (ptr) g_lua_used -= osize; free(ptr); return nullptr; }
  if (g_fail_after == 0) return nullptr;
  if (g_fail_size && nsize >= g_fail_size) return nullptr;
  if (g_fail_after > 0) g_fail_after--;
  void *p = realloc(ptr, nsize);
  if (p) { g_lua_used += nsize - (ptr ? osize : 0); if (g_lua_used > g_lua_peak) g_lua_peak = g_lua_used; }
  return p;
}

struct Disp { uint8_t id; bool invoked; Z2S_HttpResult *r; };
static int trampoline(lua_State *L) {
  auto *d = (Disp *)lua_touserdata(L, 1);
  d->invoked = Z2S_luaHttpDispatch(L, d->id, &d->r);
  return 0;
}

// delivers events like Z2S_LuaEngine::handleEvent; returns number delivered
static int pump(lua_State *L, uint32_t ms, int want = 1 << 30) {
  int n = 0; uint32_t t0 = millis();
  while (millis() - t0 < ms && n < want) {
    Z2S_LuaEvent ev;
    if (!Z2S_LuaEngine::instance().takeEvent(ev)) { delay(5); continue; }
    CHECK(ev.event_id == Z2S_SUPLA_EVENT_ON_HTTP_DONE);
    int top = lua_gettop(L);
    Disp d{ev.watch_slot, false, Z2S_httpTake(ev.watch_slot)};
    lua_pushcfunction(L, trampoline);
    lua_pushlightuserdata(L, &d);
    int st = lua_pcall(L, 1, 0, 0);
    Z2S_httpFreeResult(d.r);   // like Z2S_LuaEngine::handleEvent
    if (st != LUA_OK) { printf("  handler error: %s\n", lua_tostring(L, -1)); lua_pop(L, 1); }
    CHECK(lua_gettop(L) == top);
    n++;
  }
  return n;
}

static bool runLua(lua_State *L, const char *code) {
  if (luaL_loadstring(L, code) != LUA_OK || lua_pcall(L, 0, 0, 0) != LUA_OK) {
    printf("  lua error: %s\n", lua_tostring(L, -1)); lua_pop(L, 1); return false;
  }
  return true;
}

static lua_State *newVM() {
  lua_State *L = lua_newstate(luaAlloc, nullptr, 0);
  luaL_requiref(L, "_G", luaopen_base, 1); lua_pop(L, 1);
  luaL_requiref(L, "string", luaopen_string, 1); lua_pop(L, 1);
  luaL_requiref(L, "table", luaopen_table, 1); lua_pop(L, 1);
  luaL_requiref(L, "math", luaopen_math, 1); lua_pop(L, 1);
  static const luaL_Reg f[] = {{"http", Z2S_luaHttp}, {"urlencode", Z2S_luaUrlencode}, {nullptr, nullptr}};
  luaL_newlib(L, f);
  lua_setglobal(L, "z2s");
  return L;
}


int main(int, char **argv) {
  const std::string P = std::string("http://127.0.0.1:") + argv[1];
  const std::string S = std::string("https://localhost:") + argv[2];
  const std::string G = std::string("https://localhost:") + argv[3];   // 16 KB TLS records
  lua_State *L = newVM();
  CHECK(runLua(L, ("P='" + P + "' S='" + S + "' G='" + G + "'").c_str()));

  // what the 400 channels give; url, limit
  CHECK(runLua(L, R"(
    PATHS = {"*.id", "*.caption", "*.state.value", "*.state.connected"}
    function channels(base)
      R = nil
      assert(z2s.http({url = base .. "/channels", json = PATHS, max_body = 700000, timeout = 30},
                      function(r) R = r end))
    end
    function good()
      assert(R.ok, R.err)
      local v = R.values
      assert(#v["*.id"] == 400 and v["*.id"][400] == 1399 and v["*.caption"][400] == "Kana\197\130 399")
      assert(v["*.state.value"][5] == 0.5 and v["*.state.connected"][8] == false and R.body == nil)
    end
  )"));
  for (const char *base : {"P", "S", "G"}) {
    CHECK(runLua(L, (std::string("channels(") + base + ")").c_str()));
    CHECK(pump(L, 30000, 1) == 1);
    CHECK(runLua(L, "good()"));
  }

  // without max_body nothing changes; the error says what to do
  CHECK(runLua(L, "z2s.http({url=P..'/channels', json='*.id'}, function(r) R = r end)"));
  CHECK(pump(L, 10000, 1) == 1);
  CHECK(runLua(L, "assert(not R.ok and R.err == 'json: response larger than 49152 B, set max_body', R.err)"));
  CHECK(runLua(L, "z2s.http(P..'/big', function(r) R = r end)"));
  CHECK(pump(L, 10000, 1) == 1);
  CHECK(runLua(L, "assert(R.ok and #R.body == 16384 and R.truncated)"));

  // r.body: up to 64 KB, a smaller limit, with json
  CHECK(runLua(L, "z2s.http({url=P..'/big', max_body=50000}, function(r) R = r end)"
                  "z2s.http({url=P..'/big', max_body=10000000}, function(r) R2 = r end)"
                  "z2s.http({url=P..'/big', max_body=100}, function(r) R3 = r end)"
                  "z2s.http({url=P..'/channels', json='*.id', keep_body=true, max_body=700000}, function(r) R4 = r end)"
                  "z2s.http({url=P..'/json', max_body=60000}, function(r) R5 = r end)"));
  CHECK(pump(L, 20000, 5) == 5);
  CHECK(runLua(L, "assert(#R.body == 50000 and R.truncated and #R2.body == 65536 and #R3.body == 100)"
                  "assert(R4.ok and #R4.body == 65536 and R4.truncated and #R4.values['*.id'] == 400)"
                  "assert(R5.ok and not R5.truncated and R5.body:find('Krak'))"
                  "assert(not pcall(z2s.http, {url=P, max_body=0}) and not pcall(z2s.http, {url=P, max_body='x'}))"));

  // json_null, body_total, up to 64 paths
  Z2S_luaPushJsonNull(L);
  lua_setglobal(L, "NULL");
  CHECK(runLua(L, R"(
    J = {"*.on", "*.a", "0.a", "1.a", "9.a"}
    z2s.http({url=P..'/nulls', json=J}, function(r) R = r end)
    z2s.http({url=P..'/nulls', json=J, json_null=true}, function(r) R2 = r end)
    z2s.http({url=P..'/channels', json='*.id'}, function(r) R3 = r end)
    z2s.http({url=P..'/channels', json='*.id', max_body=700000}, function(r) R4 = r end)
    z2s.http({url=P..'/big', max_body=100}, function(r) R5 = r end)
    z2s.http({url='http://127.0.0.1:1/'}, function(r) R6 = r end)
    MANY = {} for i = 1, 64 do MANY[i] = '*.f' .. i end MANY[64] = '*.id'
    z2s.http({url=P..'/channels', json=MANY, json_null=true, max_body=700000}, function(r) R7 = r end)
  )"));
  CHECK(pump(L, 30000, 7) == 7);
  CHECK(runLua(L, R"(
    local function eq(t, ...) local w = {...} assert(#t == #w, #t) for i = 1, #w do assert(rawequal(t[i], w[i]), i) end end
    eq(R.values["*.on"], true, false, false, false, true)
    eq(R.values["*.a"], 1, false, "x", false, false)
    eq(R2.values["*.on"], true, false, NULL, NULL, true)
    eq(R2.values["*.a"], 1, NULL, "x", NULL, NULL)
    for _, r in ipairs({R, R2}) do assert(r.values["0.a"] == 1 and r.values["1.a"] == nil and r.values["9.a"] == nil) end
    assert(R.body_total == 95, R.body_total)
    assert(not R3.ok and R3.body_total == R4.body_total and R4.ok and R4.body_total > 600000, R3.body_total)
    assert(#R5.body == 100 and R5.truncated and R5.body_total > 65536 and R6.body_total == 0)
    assert(R7.ok and R7.values["*.id"][400] == 1399 and #R7.values["*.f1"] == 400 and R7.values["*.f63"][400] == NULL)
    MANY[65] = '*.x'
    local ok, e = pcall(z2s.http, {url=P, json=MANY}) assert(not ok and e:find("1..64 paths", 1, true), e)
  )"));

  // not enough PSRAM: refused before anything is sent
  g_fake_psram = 800000;
  CHECK(runLua(L, "channels(P)"));
  CHECK(pump(L, 10000, 1) == 1);
  CHECK(runLua(L, "assert(not R.ok and R.status == 0 and R.err:find('low memory (max_body 700000', 1, true), R.err)"));
  g_fake_psram = 5 << 20;

  // 2 MB of PSRAM: the old limits
  Z2S_LuaEngine::small = true;
  CHECK(runLua(L, "channels(P) z2s.http({url=P..'/big', max_body=60000}, function(r) R2 = r end)"));
  CHECK(pump(L, 10000, 2) == 2);
  CHECK(runLua(L, "assert(not R.ok and R.err == 'json: response larger than 49152 B' and #R2.body == 16384, R.err)"));
  CHECK(runLua(L, "local ok, e = pcall(z2s.http, {url=P, json=MANY}) assert(not ok and e:find('1..16 paths', 1, true), e)"));
  Z2S_LuaEngine::small = false;

  lua_close(L);
  Z2S_httpNewGeneration();
  printf("%d checks, %d failed\n", g_checks, g_fail);
  fflush(stdout);
  _exit(g_fail ? 1 : 0);   // the HTTP task never ends on the S3
}
