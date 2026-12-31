// Host test of max_body, built like the S3 (CONFIG_SPIRAM): answers of 660 KB
// for json paths, up to 64 KB for r.body. Same set-up as luasim.cpp.
#include <WiFi.h>
#include <esp_heap_caps.h>
#include "z2s_http.h"
#include "z2s_lua_http.h"
#include "z2s_lua_engine.h"
#include "z2s_lua_data.h"
#include "z2s_lua_library.h"
#include "z2s_secrets.h"
#include "z2s_tls_verify.h"
#include <z2s_little_fs.h>
#include <Z2S_custom_actions_events.h>
#include <fstream>
#include <sstream>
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


static std::string readFile(const char *name) {
  std::ifstream f(name);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}

static bool has(const char *text) { return g_files["lua_keys.z2s"].find(text) != std::string::npos; }

// {{name}} in the body and save = {...}: OAuth tokens that the script never sees
static void tokens(lua_State *L, const std::string &T, const std::string &B) {
  const std::string ca = readFile("ca.crt");
  CHECK(Z2S_caSave(ca.c_str(), ca.size()) == Z2S_CaResult::OK);
  CHECK(!Z2S_secretSave("id", "localhost", "me") && !Z2S_secretSave("sec", "localhost", "s\"e\\c&r=t"));
  CHECK(!Z2S_secretSave("acc", "localhost", "-") && !Z2S_secretSave("ref", "localhost", "R0"));
  CHECK(!Z2S_secretSave("other", "other.example", "OTHER"));
  CHECK(runLua(L, ("T='" + T + "' B='" + B + "'").c_str()));
  CHECK(runLua(L, R"(
    JS = {["Content-Type"] = "application/json; charset=utf-8"}
    BODY = '{"client_id":"{{id}}","client_secret":"{{sec}}","refresh_token":"{{ref}}"}'
    function req(how, t)
      R = nil
      local q = {url = T .. "/token" .. (how and "?" .. how or ""), headers = JS, body = BODY,
                 save = {access_token = "acc", refresh_token = "ref"},
                 json = {"expires_in", "error", "*.x"}}
      q.json[3] = nil
      for k, v in pairs(t or {}) do q[k] = v if v == 0 then q[k] = nil end end
      assert(z2s.http(q, function(r) R = r end))
    end
    -- nothing in r may have a token
    function clean(t)
      for k, v in pairs(t or R) do
        if type(v) == "table" then clean(v)
        else assert(not tostring(v):find("^[AR]%d") and not tostring(v):find("NEW"), tostring(k) .. "=" .. tostring(v)) end
      end
      assert(R.body == nil)
    end
  )"));
  auto run = [&](const char *code, const char *check) {
    CHECK(runLua(L, code));
    CHECK(pump(L, 35000, 1) == 1);
    const bool ok = runLua(L, check);
    if (!ok) runLua(L, "print(R.status, R.err, R.saved)");
    CHECK(ok);
    CHECK(runLua(L, "clean()"));
  };
  const char *GOOD = "assert(R.ok and R.saved == true and not R.err and R.values.expires_in == 7200, R.err)";

  run("req()", GOOD);
  CHECK(has("acc\tlocalhost\tA1\n") && has("ref\tlocalhost\tR1\n") && has("other\tother.example\tOTHER\n"));
  CHECK(g_files.size() == 2);
  // the new access token works in a header, the refresh token once more
  run("z2s.http({url=T..'/whoami', headers={Authorization='Bearer {{acc}}'}, json='x'}, function(r) R=r end)",
      "assert(R.status == 200 and R.saved == nil, R.status)");
  run("req()", GOOD);
  CHECK(has("\tA2\n") && has("\tR2\n") && !has("R1"));
  // a server with 16 KB TLS records only: no second try needed, big answer
  run("req('pad', {url = B .. '/token?pad'})", GOOD);
  CHECK(has("\tR90\n"));
  run("z2s.http(T .. '/token?sync', function(r) R=r R.body=nil end)", "assert(R.status == 200)");
  // a form body
  run("req(nil, {headers={['content-type']='application/x-www-form-urlencoded'}, "
      "body='client_id={{id}}&client_secret={{sec}}&refresh_token={{ref}}'})", GOOD);
  CHECK(has("\tR4\n"));
  // fields inside lists; other ways to the same text give nothing
  run("req('nested', {save={['data.tokens.0']='acc', ['data.tokens.1']='ref'}, "
      "json={'expires_in','data.tokens','copy','data.tokens.01','data.tokens.*'}})",
      "assert(R.saved and R.values.expires_in == 7200 and R.values.copy == nil and R.values['data.tokens.01'] == nil"
      " and R.values['data.tokens'][1] == false and #R.values['data.tokens.*'] == 2, R.err)");
  CHECK(has("\tA5\n") && has("\tR5\n"));
  // without json
  run("req(nil, {json=0})", "assert(R.ok and R.saved and R.values == nil, R.err)");
  // longest value
  run("req('long')", GOOD);
  run("req()", GOOD);
  CHECK(has("\tR8\n"));

  // wrong answers: the keys stay as they are, no write
  const std::string before = g_files["lua_keys.z2s"];
  const int writes = g_fs_writes;
  for (const char *how : {"part", "number", "bad", "nul", "toolong", "empty"})
    run((std::string("req('") + how + "')").c_str(),
        "assert(R.saved == false and not R.ok and R.status == 200 and R.values.expires_in == 7200"
        " and R.err == 'save: no usable text in refresh_token', R.err)");
  run("req('err', {json={'expires_in','access_token.x'}})", "assert(R.status == 500 and R.saved == false and not R.ok)");
  run("req('html')", "assert(R.saved == false and not R.ok and R.err:find('not JSON'), R.err)");
  run("req('cut')", "assert(R.saved == false and not R.ok and R.err:find('end of the body'), R.err)");
  run("req('redir')", "assert(R.saved == false and R.status == 303 and not R.ok)");
  run("req(nil, {body='{\"client_secret\":\"x\"}'})",
      "assert(R.status == 401 and R.saved == false and R.values.error == 'invalid_client')");
  // refused before sending: the refresh token is still good after all of these
  run("req(nil, {save={access_token='acc', refresh_token='nokey'}})", "assert(R.status == 0 and R.err == 'key: nokey is not stored', R.err)");
  run("req(nil, {save={access_token='acc', refresh_token='other'}})", "assert(R.status == 0 and R.err == 'key: other is for another host', R.err)");
  run("req(nil, {body='{{nokey}}'})", "assert(R.status == 0 and R.err == 'key: nokey is not stored', R.err)");
  run("req(nil, {body='{{other}}'})", "assert(R.status == 0 and R.err == 'key: other is for another host', R.err)");
  run("req(nil, {json={'expires_in.0'}, save={['expires_in.a']='acc'}})", "assert(R.status == 0 and R.err:find('fit together'), R.err)");
  g_fs_free = 8192;
  run("req()", "assert(R.status == 0 and R.err:find('file system is full'), R.err)");
  g_fs_free = 1 << 20;
  g_fake_largest = 12000;
  run("req()", "assert(R.status == 0 and R.saved == false and R.err:find('low memory'), R.err)");
  g_fake_largest = 100000;
  g_fake_psram = 200000;
  run("req()", "assert(R.status == 0 and R.err == 'save: low memory', R.err)");
  g_fake_psram = 5 << 20;
  CHECK(g_files["lua_keys.z2s"] == before && g_fs_writes == writes);

  // the flash refuses: the new tokens are used from RAM and written later
  g_fs_refuse = 1;                                    // the second try works
  run("req()", GOOD);
  CHECK(has("\tR9\n"));
  g_fs_garble = 1;                                    // read back and written again
  run("req()", GOOD);
  CHECK(has("\tR10\n"));
  g_fs_refuse = 1000;
  run("req()", "assert(R.saved == false and not R.ok and R.err:find('only in RAM') and R.values.expires_in == 7200, R.err)");
  CHECK(has("\tR10\n"));
  run("z2s.http({url=T..'/whoami', headers={Authorization='Bearer {{acc}}'}, json='x'}, function(r) R=r end)", "assert(R.status == 200)");
  run("req()", "assert(R.saved == false and R.err:find('only in RAM'), R.err)");   // from RAM, again to RAM
  CHECK(has("\tR10\n"));
  g_fs_refuse = 0;
  Z2S_secretsFlush();
  CHECK(has("\tA12\n") && has("\tR12\n"));
  g_fs_refuse = 1000;
  run("req()", "assert(not R.saved)");
  g_fs_refuse = 0;
  CHECK(!Z2S_secretSave("id", "localhost", "me2"));   // a change in the GUI takes them along
  CHECK(has("\tR13\n") && has("\tme2\n"));
  run("req()", GOOD);
  CHECK(has("\tR14\n"));

  // the script is reloaded while the server answers: the tokens are stored anyway
  CHECK(runLua(L, "req()"));
  Z2S_httpNewGeneration();
  delay(1500);
  Z2S_LuaEvent ev;
  while (Z2S_LuaEngine::instance().takeEvent(ev)) {}
  CHECK(has("\tR15\n") || has("\tR14\n"));            // R14: it had not started yet
  run("req()", GOOD);

  // argument errors
  CHECK(runLua(L, R"(
    local function no(t, want)
      local q = {url = T .. "/token", headers = JS, body = BODY}
      for k, v in pairs(t) do q[k] = v end
      local ok, e = pcall(z2s.http, q)
      assert(not ok and e:find(want, 1, true), tostring(e))
    end
    local S = {access_token = "acc"}
    no({save = "acc"}, "must be a table") no({save = {}}, "empty")
    no({save = S, keep_body = true}, "keep_body")
    no({save = S, json = "access_token"}, "is saved")
    no({save = {access_token = 5}}, "name of a stored key") no({save = {access_token = "a b"}}, "name of a stored key")
    no({save = {"acc"}}, "bad field") no({save = {["a.*"] = "acc"}}, "bad field")
    no({save = {a = "acc", b = "acc"}}, "twice")
    no({save = {a = "a", b = "b", c = "c", d = "d", e = "e"}}, "at most 4")
    no({save = S, url = P .. "/token", body = "x"}, "https://")
    no({headers = {["Content-Type"] = "text/plain"}}, "Content-Type")
    no({headers = {}}, "Content-Type")
  )"));
  // http:// or no name in it: the body is sent as it is
  CHECK(runLua(L, "z2s.http({url=P..'/echo', body='{{id}}', json='body'}, function(r) R=r end)"));
  CHECK(pump(L, 5000, 1) == 1);
  CHECK(runLua(L, "assert(R.values.body == '{{id}}', R.values.body)"));

  CHECK(!Z2S_secretDelete(nullptr) && Z2S_caSave("", 0) == Z2S_CaResult::OK && g_files.empty());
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

  tokens(L, std::string("https://localhost:") + argv[4], std::string("https://localhost:") + argv[5]);

  lua_close(L);
  Z2S_httpNewGeneration();
  printf("%d checks, %d failed\n", g_checks, g_fail);
  fflush(stdout);
  _exit(g_fail ? 1 : 0);   // the HTTP task never ends on the S3
}
