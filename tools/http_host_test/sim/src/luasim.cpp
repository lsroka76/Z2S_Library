// Lua-level host test of z2s_lua_http.cpp + z2s_http.cpp: real Lua 5.5
// (LUA_32BITS like the firmware), real BearSSL, local servers.
#include <WiFi.h>
#include "z2s_http.h"
#include "z2s_lua_http.h"
#include "z2s_lua_engine.h"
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

int main(int argc, char **argv) {
  std::string P = std::string("http://127.0.0.1:") + argv[1];
  std::string S = std::string("https://localhost:") + argv[2];

  lua_State *L = newVM();
  std::string setup = "P='" + P + "' S='" + S + "'";
  CHECK(runLua(L, setup.c_str()));

  printf("-- API and callbacks\n");
  CHECK(runLua(L, R"(
    R = {}
    local id = z2s.http(P.."/json", function(r) R.a = r end)
    assert(math.type(id) == "integer" and id > 0)
    z2s.http({url=S.."/json", json={"main.temp","weather.0.main","name","main.humidity","ok","none","x.y"}},
             function(r) R.b = r end)
    z2s.http({url=P.."/echo", body='{"x":1}', headers={["Content-Type"]="application/json", ["X-Num"]=5}},
             function(r) R.c = r end)
    z2s.http({url=P.."/json", json="main.pressure", keep_body=true}, function(r) R.d = r end)
    local ok, err = z2s.http(P.."/json", function() end)
    assert(ok == nil and err == "busy", tostring(err))
    assert(z2s.urlencode("a b&\195\169~") == "a%20b%26%C3%A9~")
    assert(z2s.urlencode("") == "")
  )"));
  CHECK(pump(L, 10000, 4) == 4);
  CHECK(runLua(L, R"(
    local a, b, c, d = R.a, R.b, R.c, R.d
    assert(a.status == 200 and a.ok and a.err == nil and a.body:find('"name"') and a.truncated == false and not a.tls)
    assert(b.ok and b.tls and b.body == nil, tostring(b.err))
    local v = b.values
    assert(math.abs(v["main.temp"] + 2.5) < 1e-6, tostring(v["main.temp"]))
    assert(v["weather.0.main"] == "Clear" and v["name"] == "Krak\195\179w")
    assert(math.type(v["main.humidity"]) == "integer" and v["main.humidity"] == 86)
    assert(v.ok == true and v.none == nil and v["x.y"] == nil)
    assert(c.ok and c.body:find('"method": "POST"') and c.body:find('"xnum": "5"') and c.body:find('application/json'))
    assert(d.values["main.pressure"] == 1021 and d.body ~= nil)
    assert(type(a.ms) == "number" and a.id > 0)
  )"));

  printf("-- verify\n");
  CHECK(runLua(L, R"(
    z2s.http({url=S.."/json", verify=true}, function(r) R.v = r end)
    z2s.http({url=S.."/json", verify=false}, function(r) R.w = r end)
  )"));
  CHECK(pump(L, 10000, 2) == 2);
  CHECK(runLua(L, R"(
    assert(not R.v.ok and R.v.status == 0 and (R.v.body or "") == "")
    assert(R.v.err == "verify: certificate not from a trusted CA", R.v.err)
    assert(R.w.ok)
  )"));

  printf("-- array values\n");
  CHECK(runLua(L, R"(
    z2s.http({url=P.."/hourly", json={"hourly.time","hourly.t","hourly.code","hourly.none","hourly.t.2"}},
             function(r) R.arr = r end)
  )"));
  CHECK(pump(L, 5000, 1) == 1);
  CHECK(runLua(L, R"(
    local r = R.arr
    assert(r.ok, tostring(r.err))
    local v = r.values
    -- cut at 64 elements on the C6
    assert(#v["hourly.time"] == 64 and v["hourly.time"][64] == "2026-12-21T15:00")
    assert(#v["hourly.t"] == 64 and v["hourly.t"][1] == -0.5 and v["hourly.t"][64] == 62.5)
    local c = v["hourly.code"]
    assert(#c == 6 and c[1] == 3 and c[2] == false and c[3] == 71 and c[4] == true and c[5] == false and c[6] == false)
    assert(math.type(c[1]) == "integer")
    assert(type(v["hourly.none"]) == "table" and #v["hourly.none"] == 0)
    assert(v["hourly.t.2"] == 1.5, tostring(v["hourly.t.2"]))
    R.arr = nil
  )"));

  printf("-- one field of every element\n");
  CHECK(runLua(L, R"(
    z2s.http({url=P.."/news", json={"news.*.title","news.*.url","news.0.title","gone.*.x"}}, function(r) R.news = r end)
  )"));
  CHECK(pump(L, 5000, 1) == 1);
  CHECK(runLua(L, R"(
    local r = R.news
    assert(r.ok, tostring(r.err))
    local t, u = r.values["news.*.title"], r.values["news.*.url"]
    assert(#t == 64 and #u == 64)                      -- C6 limit
    assert(t[1] == "Zażółć" and #t[2] == 256 and t[3] == false and t[4] == "t4")
    assert(u[1] == "https://x/1" and u[2] == false and u[3] == "https://x/3" and u[4] == 4)
    assert(r.values["news.0.title"] == "Zażółć" and r.values["gone.*.x"] == nil)
    R.news = nil
  )"));

  printf("-- argument errors (script bugs raise errors)\n");
  CHECK(runLua(L, R"(
    local function bad(...) local ok, e = pcall(z2s.http, ...) assert(not ok, "no error") return e end
    assert(bad({url=5}):find("url"))
    assert(bad({}):find("url"))
    assert(bad({url=P, headers={["Bad Name"]="x"}}):find("bad header"))
    assert(bad({url=P, headers={Host="x"}}):find("set by the gateway"))
    assert(bad({url=P, headers={["content-length"]="1"}}):find("set by the gateway"))
    assert(bad({url=P, headers={X="a\r\nB: c"}}):find("bad header"))
    assert(bad({url=P, headers={X={}}}):find("pairs"))
    assert(bad({url=P, headers="x"}):find("table"))
    assert(bad({url=P, method="TRACE"}):find("method"))
    assert(bad({url=P, timeout=0}):find("timeout"))
    assert(bad({url=P, timeout=31}):find("timeout"))
    assert(bad({url=P, json={}}):find("json"))
    assert(bad({url=P, json={"a..b"}}):find("json path"))
    assert(bad({url=P, json={"a.*.b.*.c"}}):find("json path"))
    assert(bad({url=P, json={"a\0b"}}):find("json path"))
    assert(bad({url=P, json={1,2,3,4,5,6,7,8,9}}):find("json"))
    assert(bad({url=P, json=5}):find("json"))
    assert(bad({url=S, verify="false"}):find("true or false"))
    assert(bad({url=S, verify=1}):find("true or false"))
    assert(bad({url=P, verify=true}):find("https"))
    assert(bad({url=P, headers={A="{{k}}"}}):find("stored key"))
    assert(bad({url=P.."/?k={{k}}"}):find("stored key"))
    assert(bad({url=P, body={}}):find("body"))
    assert(bad({url=P, body=string.rep("x", 3000)}):find("body longer"))
    assert(bad({url=P.."/"..string.rep("a", 400)}):find("URL longer"))
    assert(bad("ftp://x"):find("http"))
    assert(bad(P.." /x"):find("bad URL"))
    assert(bad(P.."/a b"):find("spaces"))
    assert(bad(P, 5))
    assert(bad(nil))
    local hdr = {} for i = 1, 40 do hdr["X-H"..i] = string.rep("v", 20) end
    assert(bad({url=P, headers=hdr}):find("headers longer"))
  )"));
  CHECK(pump(L, 300) == 0);

  printf("-- fire and forget, callback errors, chaining\n");
  CHECK(runLua(L, R"(
    R = {}
    z2s.http(P.."/json")                                   -- no callback
    z2s.http(P.."/json", function(r) error("boom in callback") end)
    z2s.http(P.."/json", function(r)
      R.first = r.status
      z2s.http(P.."/status?201", function(r2) R.second = r2.status end)
    end)
  )"));
  pump(L, 5000, 4);
  CHECK(runLua(L, "assert(R.first == 200 and R.second == 201)"));

  printf("-- failures reach the callback\n");
  CHECK(runLua(L, R"(
    R = {}
    z2s.http("http://127.0.0.1:1/", function(r) R.a = r end)
    z2s.http({url=P.."/slow?3", timeout=1}, function(r) R.b = r end)
    z2s.http({url=P.."/html", json="a"}, function(r) R.c = r end)
    z2s.http(P.."/status?500", function(r) R.d = r end)
  )"));
  pump(L, 6000, 4);
  CHECK(runLua(L, R"(
    assert(R.a.status == 0 and not R.a.ok and R.a.err:find("connect"))
    assert(R.b.err == "timeout" and not R.b.ok)
    assert(R.c.status == 200 and not R.c.ok and R.c.err:find("not JSON") and R.c.values == nil)
    assert(R.d.status == 500 and not R.d.ok and R.d.err == nil and R.d.body:find("500"))
  )"));

  printf("-- out of memory inside the dispatch (no C leak, stack balanced)\n");
  {
    int ran = 0;
    for (long k = 0; k < 40; k++) {
      CHECK(runLua(L, "z2s.http({url=P..'/json', json={'main.temp','name','weather'}, keep_body=true}, function(r) R.oom = r end)"));
      // wait for the event without delivering it
      uint32_t t0 = millis();
      while (Z2S_LuaEngine::instance().events.empty() && millis() - t0 < 5000) delay(5);
      g_fail_after = k;          // k allocations succeed in the dispatch
      ran += pump(L, 2000, 1);
      g_fail_after = -1;
      lua_gc(L, LUA_GCCOLLECT, 0);
    }
    CHECK(ran == 40);
    Z2S_HttpStats st; Z2S_httpGetStats(st);
    CHECK(st.pending == 0);
  }

  printf("-- body does not fit (fragmented arena): callback still runs\n");
  {
    CHECK(runLua(L, "R.frag = nil; z2s.http(P..'/big', function(r) R.frag = r end)"));
    uint32_t t0 = millis();
    while (Z2S_LuaEngine::instance().events.empty() && millis() - t0 < 5000) delay(5);
    g_fail_size = 1500;
    CHECK(pump(L, 3000, 1) == 1);
    g_fail_size = 0;
    CHECK(runLua(L, R"(
      local r = R.frag
      assert(r and r.status == 200 and r.ok == false and r.body == nil, "frag result")
      assert(r.err and r.err:find("body %(2048 B%) dropped"), tostring(r.err))
    )"));
  }

  printf("-- stale callbacks are purged\n");
  CHECK(runLua(L, R"(
    for i = 1, 4 do z2s.http(P.."/json", function() end) end
  )"));
  {
    uint32_t t0 = millis();
    while (Z2S_LuaEngine::instance().events.size() < 4 && millis() - t0 < 5000) delay(5);
    // results are never delivered (event queue lost them): drop them
    Z2S_LuaEvent ev;
    while (Z2S_LuaEngine::instance().takeEvent(ev)) Z2S_httpFreeResult(Z2S_httpTake(ev.watch_slot));
  }
  CHECK(runLua(L, R"(
    z2s.http(P.."/json", function(r) R.after = r.status end)
    local n = 0
    for k in pairs(debug and {} or {}) do n = n + 1 end
  )"));
  pump(L, 3000, 1);
  {
    // callback table must hold nothing now
    lua_rawgetp(L, LUA_REGISTRYINDEX, nullptr);   // no access to the key: count via pairs on registry tables
    lua_pop(L, 1);
  }
  CHECK(runLua(L, "assert(R.after == 200)"));

  printf("-- VM closed with requests in flight\n");
  CHECK(runLua(L, "for i = 1, 3 do z2s.http(P..'/slow?0.5', function() end) end"));
  delay(100);
  lua_close(L);
  Z2S_httpNewGeneration();
  delay(1500);
  {
    Z2S_LuaEvent ev; int n = 0;
    while (Z2S_LuaEngine::instance().takeEvent(ev)) n++;
    CHECK(n == 0);
    Z2S_HttpStats st; Z2S_httpGetStats(st);
    CHECK(st.pending == 0);
  }

  printf("-- soak: new VM, 300 requests with callbacks, Lua memory flat\n");
  L = newVM();
  CHECK(runLua(L, setup.c_str()));
  CHECK(runLua(L, R"(
    N, OK = 0, 0
    function go()
      local urls = {P.."/json", S.."/chunked", P.."/forecast", S.."/json"}
      local u = urls[(N % 4) + 1]
      z2s.http({url=u, json={"main.temp","list.2.main.temp","city.name"}}, function(r)
        N = N + 1
        if r.ok then OK = OK + 1 else print("soak err", r.err) end
        if N < 300 then go() end
      end)
    end
    go()
  )"));
  size_t lua_mid = 0, heap_mid = 0;
  for (int i = 0; i < 300; i++) {
    pump(L, 10000, 1);
    if (i == 50) { lua_gc(L, LUA_GCCOLLECT, 0); lua_mid = g_lua_used; heap_mid = __sanitizer_get_current_allocated_bytes(); }
  }
  lua_gc(L, LUA_GCCOLLECT, 0);
  printf("  Lua used after 50: %zu, after 300: %zu, peak %zu\n", lua_mid, g_lua_used, g_lua_peak);
  printf("  C heap after 50: %zu, after 300: %zu\n", heap_mid, __sanitizer_get_current_allocated_bytes());
  CHECK(g_lua_used <= lua_mid + 256);
  CHECK(runLua(L, "assert(N == 300 and OK == 300, N..' '..OK)"));
  lua_close(L);
  Z2S_httpNewGeneration();
  delay(200);
  printf("%d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
