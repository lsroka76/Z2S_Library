#include <Arduino.h>
#include <LittleFS.h>
#include <esp_task_wdt.h>
#include <random>
#include <Z2S_Lua_API.h>
#include "z2s_lua_data.h"
#include "z2s_lua_library.h"

static uint32_t g_now = 1000;
#define millis() g_now
#include "z2s_lua_storage.cpp"   // the test sets the clock and "restarts" it
#undef millis

SemaphoreHandle_t saveMutex = nullptr;
static StaticSemaphore_t s_fs_mtx;
bool _restart_scheduled = false;

namespace St = Z2S_LuaStorage;
namespace Lib = Z2S_LuaLib;
typedef std::string Str;

static Str g_console;
extern "C" void z2s_lua_write(const char* s, size_t l) { g_console.append(s, l); }

static int g_checks = 0;
#define CHECK(c) do { ++g_checks; if (!(c)) { \
  printf("FAILED line %d: %s\n%s\n", __LINE__, #c, g_console.c_str()); exit(1); } } while (0)

/*****************************************************************************/
static long g_fail_after = -1;    // Lua allocations until they fail, -1 = never
static void* luaAlloc(void*, void* p, size_t, size_t n) {
  if (n == 0) { free(p); return nullptr; }
  if (g_fail_after == 0) return nullptr;
  if (g_fail_after > 0) --g_fail_after;
  return realloc(p, n);
}
static lua_State* newVM() {
  lua_State* L = lua_newstate(luaAlloc, nullptr, 0);
  z2s_lua_open_lazy_stdlib(L);
  static const luaL_Reg none[] = {{nullptr, nullptr}};
  z2s_lua_lazy_newlib(L, none, 6);
  Z2S_luaAddDataLibs(L);
  CHECK(lua_gettop(L) == 1);
  lua_setglobal(L, "z2s");
  return L;
}
static void run(lua_State* L, const char* code, int line) {
  ++g_checks;
  if (luaL_loadstring(L, code) != LUA_OK || lua_pcall(L, 0, 0, 0) != LUA_OK) {
    printf("FAILED line %d: %s\n", line, lua_tostring(L, -1));
    exit(1);
  }
}
#define RUN(code) run(L, code, __LINE__)

static void testJson() {
  lua_State* L = newVM();
  RUN(R"(
    local J = z2s.json
    local function same(text, want)
      local v, e = J.decode(text)
      assert(e == nil, e)
      local t, e2 = J.encode(v)
      assert(t == (want or text), tostring(t) .. " " .. tostring(e2))
    end
    same('{}') same('[]') same('[[],{}]') same('null') same('true') same('"a"') same('-12')
    same('[1,2.5,"x",true,false,null,{"a":[1]}]')
    same(' { "a" : [ 1 , 2 ] } ', '{"a":[1,2]}')
    same('4.31') same('3.97') same('0.1') same('1e+20') same('5.0') same('-0.0')
    same('16777216.0') same('2147483647') same('-2147483648')
    same('"\\u0105\\u20ac\\ud83d\\ude00\\/"', '"\196\133\226\130\172\240\159\152\128/"')
    same('"\\ud83d x"', '"\239\191\189 x"')
    same('"\\"\\\\\\n\\r\\t\\u0001\\b"', '"\\"\\\\\\n\\r\\t\\u0001\\u0008"')
    same('"\\u0000"')
    same('\239\187\191[1]', '[1]')
    same('{"a":1,"a":2}', '{"a":2}')
    same('{"a":1,"a":null}', '{}')

    local v = J.decode('{"a":null,"b":[1,null,3],"n":3000000000}')
    assert(v.a == nil and #v.b == 3 and v.b[2] == J.null and v.b[3] == 3)
    assert(math.type(v.n) == "float" and v.n > 2.9e9)
    assert(math.type(J.decode("7")) == "integer" and math.type(J.decode("7.0")) == "float")

    local bad = {'', ' ', '{', '[', '[1,]', '[1 2]', '{"a"}', '{"a":}', '{"a":1,}', '{a:1}', "{'a':1}",
      '"abc', '"abc\\', '"\\x"', '"\\u12"', '"\\u12G4"', '01', '-', '1.', '.5', '1e', '+1', 'tru', 'nul', 'nan',
      '[1]]', '1 2', '<html>', '"a\nb"', '[1\0]', '"\\ud83d\\u"', '{"a":1', '[1', '{"a":1 "b"}', string.rep("[", 17)}
    for i, s in ipairs(bad) do
      local v, e = J.decode(s)
      assert(v == nil and type(e) == "string" and e:find("^json: .* at byte %d+$"), i .. " " .. s .. " " .. tostring(e))
    end
    assert(J.decode(string.rep("[", 16) .. string.rep("]", 16)))
    local v, e = J.decode(nil) assert(v == nil and e == "json: no text")
    v, e = J.decode('[1,x]') assert(e == "json: unexpected character at byte 4", e)

    assert(J.encode({}) == "{}" and J.encode(J.array()) == "[]" and J.encode(J.array({})) == "[]")
    assert(J.encode({1, 2}) == "[1,2]" and J.encode({a = J.null}) == '{"a":null}')
    assert(J.encode({cmd = "on"}) == '{"cmd":"on"}')
    local a = J.array() a[1] = "x" assert(J.encode(a) == '["x"]')
    assert(J.encode(nil) == "null")
    local function no(v, what)
      local t, e = J.encode(v)
      assert(t == nil and e:find(what, 1, true), tostring(t) .. tostring(e))
    end
    no({1, a = 2}, "both") no({[1] = 1, [3] = 1}, "gaps") no({[5] = true}, "gaps") no({[0] = 1}, "key")
    no({[true] = 1}, "key") no({[1.5] = 1}, "key") no(print, "only") no({f = print}, "only")
    no(0/0, "infinite") no(1/0, "infinite")
    local c = {} c.c = c no(c, "inside itself")
    local d = {} for i = 1, 8 do d[i] = d end no(d, "e")
    a = J.array() a.x = 1 no(a, "both")
    no(string.rep("x", 70000), "too long")
    assert(#J.encode(string.rep("x", 60000)) == 60002)
    assert(not pcall(J.array, setmetatable({}, {})) and not pcall(J.array, 5) and not pcall(J.encode))
    assert(J.array(J.decode("[]")))

    -- a big answer
    local t = {}
    for i = 1, 400 do t[i] = {id = i, caption = "Kana\197\130 " .. i, state = {on = i % 2 == 0, value = i / 8}} end
    local s = J.encode(t)
    local u = J.decode(s)
    assert(#u == 400 and u[400].state.value == 50 and u[7].caption == "Kana\197\130 7" and #s < 65536)
  )");
  CHECK(lua_gettop(L) == 0);

  // every place where Lua can run out of memory: an error, nothing leaks (ASan)
  const char* code = R"(
    local v = z2s.json.decode('{"a":[1,2,{"b":"\\u0105xx","c":null}],"dd":"eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee"}')
    local s = z2s.json.encode(v)
    local a = z2s.json.array({1})
  )";
  int errors = 0;
  for (long k = 0;; ++k) {
    CHECK(luaL_loadstring(L, code) == LUA_OK);
    g_fail_after = k;
    const int st = lua_pcall(L, 0, 0, 0);
    g_fail_after = -1;
    if (st == LUA_OK) break;
    CHECK(st == LUA_ERRMEM);
    ++errors;
    lua_settop(L, 0);
    lua_gc(L, LUA_GCCOLLECT);
  }
  CHECK(errors > 5);
  lua_close(L);
}

// Random damage: no crash; what is accepted gives the same text again
static void fuzzJson(int rounds) {
  lua_State* L = newVM();
  std::mt19937 rnd(1);
  const Str seeds[] = {
    R"({"a":[1,2.5e3,-0.1,null,true],"b":{"c":"x\u0105\n","d":[]},"e":"","f":{}})",
    R"([[[[1]]],"\ud83d\ude00",12345678901234567890,1e999,{"":0}])"};
  int accepted = 0;
  for (int i = 0; i < rounds; ++i) {
    Str s = seeds[rnd() % 2];
    for (int k = rnd() % 4; k >= 0; --k) {
      const size_t at = rnd() % (s.size() + 1);
      static const char chars[] = "{}[]\",:\\u0-.eEtfn \x01\xC4";
      if (rnd() % 3 == 0 && at < s.size()) s.erase(at, 1 + rnd() % 5);
      else if (rnd() % 2 && at < s.size()) s[at] = chars[rnd() % (sizeof(chars) - 1)];
      else s.insert(at, 1, chars[rnd() % (sizeof(chars) - 1)]);
    }
    lua_settop(L, 0);
    lua_getglobal(L, "z2s");
    lua_getfield(L, -1, "json");
    lua_getfield(L, -1, "encode");
    lua_getfield(L, -2, "decode");
    lua_pushlstring(L, s.data(), s.size());
    CHECK(lua_pcall(L, 1, 1, 0) == LUA_OK);
    if (lua_isnil(L, -1)) continue;
    CHECK(lua_pcall(L, 1, 1, 0) == LUA_OK);
    if (lua_isnil(L, -1)) continue;                       // 1e999
    const Str once = lua_tostring(L, -1);
    lua_getfield(L, 2, "decode");
    lua_pushvalue(L, -2);
    CHECK(lua_pcall(L, 1, 1, 0) == LUA_OK && !lua_isnil(L, -1));
    ++accepted;
  }
  CHECK(accepted > 10);
  lua_close(L);
}

/*****************************************************************************/

static const Str DIR = "/z2s_gateway/";
static bool has(int slot) {
  char n[24];
  snprintf(n, sizeof(n), "lua_st_%02d.z2s", slot);
  return g_files.count(DIR + n) != 0;
}
// loses what is only in RAM, then starts like the gateway
static void boot() {
  g_cut  = -1;
  g_dead = false;
  s_fs_mtx = {};
  saveMutex = &s_fs_mtx;
  St::s_mtx = nullptr;
  St::s_mtx_buf = {};
  for (uint8_t i = 0; St::s_banks && i < St::BANKS; ++i) {
    St::Bank& b = St::s_banks[i];
    b = {b.data, 0, 0, St::NO_SLOT, false, false, false, 0, 0, 0};
  }
  uint32_t used = 0;
  Lib::Running r = {};
  Lib::running(r);
  for (int i = 1; i <= Lib::SLOTS; ++i) {
    Lib::Entry e;
    if (Lib::entry(i, e) && e.used) used |= 1UL << i;
  }
  St::begin(used, r.exists, r.slot);
}
static int openRunning() {
  Lib::Running r;
  CHECK(Lib::running(r) && r.exists);
  CHECK(St::open(r.slot));
  return r.slot;
}

static void testStorage() {
  saveMutex = &s_fs_mtx;
  Lib::begin(256 * 1024);
  uint8_t a = 0, b = 0;
  CHECK(Lib::add("A", "a=1", 3, a) == Lib::Res::OK && Lib::add("B", "b=1", 3, b) == Lib::Res::OK);
  CHECK(Lib::setRunning(a) == Lib::Res::OK);
  boot();
  CHECK(openRunning() == a);
  lua_State* L = newVM();
  RUN(R"(
    local S = z2s.storage
    assert(S.get("x") == nil and S.get("x", 20) == 20 and S.get("x", false) == false)
    assert(S.set("x", 25) and S.get("x", 20) == 25 and math.type(S.get("x")) == "integer")
    assert(S.set("f", 4.31) and S.get("f") == 4.31)
    assert(S.set("no", false) and S.get("no", true) == false)
    assert(S.set("s", "a\0b") and S.get("s") == "a\0b" and S.set("e", "") and S.get("e", 1) == "")
    assert(S.set("rates", {eur = 4.31, usd = 3.97, day = "2026-12-28", l = {1, 2, 3}}))
    local r = S.get("rates", {})
    assert(r.eur == 4.31 and r.day == "2026-12-28" and #r.l == 3)
    r.eur = 1 assert(S.get("rates").eur == 4.31)          -- a copy
    assert(S.set("f", nil) and S.get("f") == nil and S.set("none", nil))
    local ok, e = S.set("bad", print) assert(ok == false and e:find("^storage: only"))
    ok, e = S.set("rates", {1, a = 1}) assert(ok == false and S.get("rates").eur == 4.31)
    ok, e = S.set("big", string.rep("x", 9000)) assert(ok == false and e == "storage: full", e)
    ok, e = S.set("big", {string.rep("x", 9000)}) assert(ok == false and e == "storage: too long", e)
    assert(not pcall(S.set, "k") and not pcall(S.set, "", 1) and not pcall(S.set, string.rep("k", 33), 1))
    assert(not pcall(S.get) and not pcall(S.set, {}, 1))
    assert(S.set(5, "n") and S.get("5") == "n" and S.set("5", nil))
    S.set("x", nil)
    local n = 4
    while S.set("k" .. n, n) do n = n + 1 end
    assert(n == 64, n)
    ok, e = S.set("more", 1) assert(ok == false and e == "storage: too many keys")
    assert(S.set("k4", 5))
    for i = 4, 63 do S.set("k" .. i, nil) end
  )");
  // when it is written
  CHECK(!has(a) && St::s_banks[0].dirty);
  St::tick(g_now += 9000);  CHECK(!has(a));
  St::tick(g_now += 1100);  CHECK(has(a) && !St::s_banks[0].dirty);
  long w = g_changes;
  RUN("z2s.storage.set('no', false) z2s.storage.set('zz', nil)");
  St::tick(g_now += 200000); CHECK(g_changes == w);        // nothing changed
  int writes = 0;
  for (int i = 0; i < 600; ++i) {                         // a change every second, 10 min
    w = g_changes;
    char c[64];
    snprintf(c, sizeof(c), "z2s.storage.set('n', %d)", i);
    RUN(c);
    St::tick(g_now += 1000);
    writes += g_changes != w;
  }
  CHECK(writes >= 8 && writes <= 10);
  RUN("z2s.storage.set('n', 0)");
  g_now += 100000; CHECK(St::flush());
  RUN("z2s.storage.set('n', -1) assert(z2s.storage.save())");
  w = g_changes; St::tick(g_now += 100);   CHECK(g_changes == w);   // too soon after the last write
  St::tick(g_now += 10000); CHECK(g_changes != w && !St::s_banks[0].dirty);

  // restart: what was saved is there, what was not is lost
  RUN("z2s.storage.set('n', -2)");
  boot();
  CHECK(openRunning() == a);
  RUN("assert(z2s.storage.get('n') == -1 and z2s.storage.get('rates').usd == 3.97 and z2s.storage.get('s') == 'a\\0b')");
  RUN("z2s.storage.set('n', -3)");
  St::close();                                              // reload or planned restart
  RUN("assert(z2s.storage.get('n', 'd') == 'd') local ok, e = z2s.storage.set('n', 1) assert(not ok and e:find('not available'))");
  CHECK(openRunning() == a);
  RUN("assert(z2s.storage.get('n') == -3)");

  // another script has its own values, also when it starts while A still runs
  CHECK(Lib::setRunning(b) == Lib::Res::OK);
  RUN("z2s.storage.set('n', 'A')");
  St::close();
  CHECK(openRunning() == b);
  RUN("assert(z2s.storage.get('n') == nil) z2s.storage.set('n', 'B')");
  St::close();
  CHECK(has(a) && has(b) && St::used(a) > 0 && St::used(b) == 6);

  // rename and save keep them, a copy starts without
  uint8_t c = 0;
  CHECK(Lib::rename(b, "B2") == Lib::Res::OK && Lib::save(b, "b=22", 4) == Lib::Res::OK);
  CHECK(Lib::copy(b, "C", c) == Lib::Res::OK && has(b) && !has(c));

  // deleted: the file goes, also when the script writes until it is stopped
  CHECK(Lib::remove(a) == Lib::Res::OK && !has(a) && St::used(a) == 0);
  CHECK(openRunning() == b);
  RUN("z2s.storage.set('n', 'B3')");
  CHECK(Lib::deleteRunning() && has(b) && Lib::remove(b) == Lib::Res::OK);
  RUN("assert(not z2s.storage.set('n', 'B4'))");
  St::close();
  CHECK(!has(b));

  // a script outside the library, then added to it while it runs
  CHECK(Lib::saveRunning("z=1", 3) == Lib::Res::OK);
  CHECK(openRunning() == 0);
  RUN("z2s.storage.set('n', 'Z')");
  CHECK(St::flush() && has(0));
  RUN("z2s.storage.set('m', 1)");
  uint8_t z = 0;
  CHECK(Lib::copy(0, "Z", z) == Lib::Res::OK && z && !has(0) && has(z));
  RUN("z2s.storage.set('n', 'Z2')");
  St::close();
  CHECK(openRunning() == z);
  RUN("assert(z2s.storage.get('n') == 'Z2' and z2s.storage.get('m') == 1)");
  // a power cut before the file moved: the next start finishes it
  g_files[DIR + "lua_st_00.z2s"] = g_files[DIR + "lua_st_0" + char('0' + z) + ".z2s"];
  g_files.erase(DIR + "lua_st_0" + char('0' + z) + ".z2s");
  g_files[DIR + "lua_st_09.z2s"] = {1, 2, 3};              // of a script that is gone
  g_files[DIR + "lua_st_09.z2s.tmp"] = {1};
  boot();
  CHECK(!has(0) && has(z) && !has(9) && !g_files.count(DIR + "lua_st_09.z2s.tmp"));

  // the Clear button, with the script running
  CHECK(openRunning() == z);
  RUN("z2s.storage.set('n', 5)");
  CHECK(St::clear(z) && !has(z) && St::used(z) == 0 && !St::s_banks[0].dirty);
  RUN("assert(z2s.storage.get('n') == nil and z2s.storage.set('n', 6))");
  CHECK(St::flush() && has(z));
  RUN("z2s.storage.set('n', nil)");
  CHECK(St::flush() && !has(z));                           // empty: no file

  // damaged and unreadable files
  RUN("z2s.storage.set('n', 7)");
  CHECK(St::flush());
  Bytes& f = g_files[DIR + "lua_st_0" + char('0' + z) + ".z2s"];
  f[f.size() - 1] ^= 1;
  g_console.clear();
  CHECK(openRunning() == z && g_console.find("damaged") != Str::npos);
  RUN("assert(z2s.storage.get('n') == nil and z2s.storage.set('n', 8))");
  CHECK(St::flush() && St::open(z));
  RUN("assert(z2s.storage.get('n') == 8)");

  // every power cut while writing leaves the old or the new values
  const auto start = g_files;
  for (long k = 1;; ++k) {
    g_files = start;
    boot();
    CHECK(openRunning() == z);
    RUN("z2s.storage.set('n', 9)");
    g_cut = k;
    bool cut = false;
    try { St::flush(); } catch (PowerCut&) { cut = true; }
    boot();
    CHECK(openRunning() == z);
    RUN("local n = z2s.storage.get('n') assert(n == 8 or n == 9, n)");
    if (!cut) { RUN("assert(z2s.storage.get('n') == 9)"); break; }
    CHECK(k < 50);
  }

  // almost full file system: refused, the script goes on, tried again later
  RUN("z2s.storage.set('big', string.rep('x', 7000))");
  const size_t total = g_total;
  g_total = fsUsed() + 20000;
  g_console.clear();
  CHECK(!St::flush() && g_console.find("almost full") != Str::npos);
  RUN("assert(#z2s.storage.get('big') == 7000)");
  g_total = total;
  w = g_changes; St::tick(g_now += 30000); CHECK(g_changes == w);
  St::tick(g_now += 31000); CHECK(g_changes != w && !St::s_banks[0].dirty);

  // values as Lua errors out of memory
  int errors = 0;
  for (long k = 0;; ++k) {
    CHECK(luaL_loadstring(L, "local t = z2s.storage.get('t', {}) t[#t + 1] = 'abcdefgh' .. #t "
                             "assert(z2s.storage.set('t', #t < 9 and t or {}))") == LUA_OK);
    g_fail_after = k;
    const int st = lua_pcall(L, 0, 0, 0);
    g_fail_after = -1;
    if (st == LUA_OK) break;
    CHECK(st == LUA_ERRMEM);
    ++errors;
    lua_settop(L, 0);
    lua_gc(L, LUA_GCCOLLECT);
    CHECK(St::flush());                                    // the lock is free
  }
  CHECK(errors > 2);
  lua_close(L);

  // random changes against a map
  std::mt19937 rnd(7);
  std::map<Str, Str> want;
  CHECK(St::clear(z));
  for (int i = 0; i < 20000; ++i) {
    Str k = "key" + std::to_string(rnd() % 90), v(rnd() % 400, 'a' + rnd() % 26);
    const bool del = rnd() % 4 == 0;
    const char* e = St::set(k.data(), k.size(), del ? St::Type::NONE : St::Type::TEXT, v.data(), v.size());
    if (!e) { if (del) want.erase(k); else want[k] = v; }
    if (i % 500 == 0) { St::close(); CHECK(St::open(z)); }
    size_t sum = 0;
    for (auto& p : want) sum += 4 + p.first.size() + p.second.size();
    CHECK(sum == St::used(z) && sum <= St::MAX_BYTES && St::s_banks[0].keys == want.size() && want.size() <= St::MAX_KEYS);
    static char buf[St::MAX_BYTES];
    size_t n;
    const St::Type t = St::get(k.data(), k.size(), buf, n);
    CHECK((t == St::Type::TEXT) == (want.count(k) == 1));
    if (want.count(k)) CHECK(Str(buf, n) == want[k]);
  }
}

int main(int argc, char** argv) {
  testJson();
  fuzzJson(argc > 1 ? atoi(argv[1]) : 30000);
  testStorage();
  printf("OK, %d checks\n", g_checks);
  return 0;
}
