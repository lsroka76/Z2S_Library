#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include "z2s_lua_fields.h"

static int checks = 0, failed = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)

static LuaForm f;
static const char* const TEXTS[] = {
  // 0: comments, texts, both separators, all kinds of keys
  R"x(-- z2s.settings{ {id="no", type="switch", tft=true} }
--[[ z2s.settings{ {id="no2", type="switch", tft=true} } ]] local s = "z2s.settings{"
--[==[ ]] z2s.settings{ ]==]
local cfg = z2s.settings{
  { id="relay", type="channel", label="Zażółć \"x\"", tft=true }, -- c
  { id='t', type='number', min=-5, max=3e1, default=16.5, step=.5, tft=true };
  { ["id"]="w", type="channels", default={1,2}, kind={"relay","light"}, tft = true, },
  { id="m", type="switch", label=[[a
b]], default=true, tft=true },
  { id="from", type="time", default="22:05", tft=true },
  { id="n", type="number", tft=true, optional=true },
  { id="web", type="number", default=3 },
  { id="off", type="number", default=3, tft=false },
}
if z2s.get(cfg.relay) then end)x",
  "if not z2s.settings then return end local c = z2s . settings ( { {id='a',type='switch',tft=true} } )",
  "z2s.settings{\n {id='a', type='number', default=60*5, tft=true} }",
  "z2s.settings{ {id='a'..'b', tft=true} }",
  "z2s.settings(fields)",
  "z2s.settings{\n\n {id='a', default=X} }",
  "z2s.settings{ {id='a' ",
  "print(1)",
  "z2s.settings{{id='a', label='\\65'}}",
  "my.z2s_settings{1} z2s.settingsx{2}",
  "z2s.settings{}",
  "z2s.settings{ {id='a', type='number', default=0x10, tft=true}, {id='b', type='time', default='25:00', tft=true}, nil, 5, "
  "{id='a_name_that_is_far_too_long', type='switch', tft=true}, {id='c', type='text', tft=true} }",
  "local x = [==[ z2s.settings{ ]==] z2s.settings{ {id='z', type='switch', tft=true, ['label'] = 'L'} } z2s.settings{ {id='y'} }",
  "z2s.settings{ {id='a', type='number', default=- 4, min=-10, tft=true} , { a = { b = { c = {} } } } }",
  "z2s.settings{ {id='unfinished",
  "",
  "'",
  "z2s.settings{ {id='a', type='switch', default=nil, tft=1} }",
  "z2s.settings{ {id='a' type='switch'} }",
  "z2s.settings{ x = {id='a', type='switch', tft=true} }",
  "z2s.settings{{id='a',type='number',tft=true,default=true1}}",
};

static std::string ids() {
  std::string s;
  for (int i = 0; i < f.count; ++i) s += (i ? " " : "") + std::string(f.field[i].id);
  if (!f.err[0]) return s;
  unsigned line = 0;
  sscanf(f.err, "z2s.settings, line %u", &line);
  return "error line " + std::to_string(line);
}

static LuaField* get(const char* id) {
  for (int i = 0; i < f.count; ++i) if (!strcmp(f.field[i].id, id)) return &f.field[i];
  return nullptr;
}

static std::string merge(const char* json, size_t cap = 4097) {
  static char out[4097];
  const size_t n = Z2S_luaFormMerge(f, json, out, cap);
  return std::string(out, n);
}

int main(int argc, char** argv) {
  if (argc > 1) {                              // for same_as_browser.js
    int n = 0;
    for (const char* t : TEXTS) {
      Z2S_luaFormParse(t, f);
      for (int k = 0; k < 2; ++k) {
        const std::string name = std::string(argv[1]) + "/" + std::to_string(n) + (k ? ".txt" : ".lua");
        FILE* o = fopen(name.c_str(), "w");
        fputs(k ? ids().c_str() : t, o);
        fclose(o);
      }
      ++n;
    }
    return 0;
  }

  Z2S_luaFormParse(TEXTS[0], f);
  CHECK(ids() == "t m from n");
  CHECK(get("t")->min == -5 && get("t")->max == 30 && get("t")->step == 0.5f && get("t")->dec == 1 && get("t")->value == 16.5f);
  CHECK(get("m")->value == 1 && !strcmp(get("m")->label, "a b") && get("from")->value == 22 * 60 + 5);
  CHECK(!get("n")->known && get("n")->optional && std::isinf(get("n")->min) && !strcmp(get("n")->label, "n"));
  CHECK(Z2S_luaHasDisplayFields(TEXTS[0]) && !Z2S_luaHasDisplayFields(TEXTS[2]) && !Z2S_luaHasDisplayFields(TEXTS[7]));
  CHECK(!Z2S_luaHasDisplayFields("z2s.settings{{id='a',type='switch'}} z2s.tft_page(1, {})"));

  // every text cut anywhere: no crash, no endless loop
  for (const char* t : TEXTS) for (size_t n = 0; n <= strlen(t); ++n) Z2S_luaFormParse(std::string(t, n).c_str(), f);
  std::string deep = "z2s.settings{";
  for (int i = 0; i < 20000; ++i) deep += "{";
  Z2S_luaFormParse(deep.c_str(), f);
  CHECK(f.err[0] && f.count == 0);
  std::string many = "z2s.settings{";
  for (int i = 0; i < 40; ++i) many += "{id='f" + std::to_string(i) + "',type='switch',tft=true},";
  Z2S_luaFormParse((many + "}").c_str(), f);
  CHECK(f.count == LuaForm::MAX);
  std::string longest = "z2s.settings{{id='a',type='switch',tft=true,label='";
  for (int i = 0; i < 40; ++i) longest += "ż";
  Z2S_luaFormParse((longest + "'}}").c_str(), f);
  CHECK(strlen(f.field[0].label) == 62);        // no half letter

  // saved values
  Z2S_luaFormParse(TEXTS[0], f);
  Z2S_luaFormValues(f, R"({"t":31,"m":false,"from":"7:00","n":2,"relay":7})");
  CHECK(get("t")->value == 16.5f && get("m")->value == 0 && get("from")->value == 1325 && get("n")->value == 2 && get("n")->known);
  Z2S_luaFormValues(f, R"({"t":"5","m":1,"from":"07:30"})");
  CHECK(get("t")->value == 16.5f && get("m")->value == 0 && get("from")->value == 450);
  Z2S_luaFormValues(f, "{broken");
  CHECK(merge(R"({"relay":7,"x":[1]})") == R"({"relay":7,"x":[1]})");      // nothing changed
  Z2S_luaFieldStep(*get("t"), 3);
  Z2S_luaFieldStep(*get("m"), 1);
  Z2S_luaFieldStep(*get("from"), -451);
  Z2S_luaFieldClear(*get("n"));
  CHECK(merge(R"({"relay":7,"n":2})") == R"({"relay":7,"t":18,"m":true,"from":"23:59"})");
  CHECK(merge("") == R"({"t":18,"m":true,"from":"23:59"})" && merge("[1]") == merge(""));
  CHECK(merge("", 20).empty());                 // too long for the file
  Z2S_luaFieldStep(*get("t"), 1);
  CHECK(merge("").find("\"t\":18.5,") != std::string::npos);

  // steps
  Z2S_luaFieldStep(*get("t"), 100);
  CHECK(get("t")->value == 30);
  Z2S_luaFieldStep(*get("t"), -1000);
  CHECK(get("t")->value == -5);
  Z2S_luaFormParse("z2s.settings{{id='a',type='number',step=0.1,min=0.3,tft=true},{id='b',type='number',tft=true,default=2.25},"
                   "{id='c',type='number',max=-3,tft=true},{id='d',type='time',tft=true}}", f);
  Z2S_luaFieldStep(*get("a"), 1);
  CHECK(get("a")->value == 0.3f && get("a")->changed);                     // starts at its minimum
  for (int i = 0; i < 1000; ++i) Z2S_luaFieldStep(*get("a"), 1);
  CHECK(merge("") == R"({"a":100.3})");
  Z2S_luaFieldStep(*get("b"), 1);
  Z2S_luaFieldStep(*get("c"), 1);
  Z2S_luaFieldStep(*get("d"), 60);
  CHECK(merge("") == R"({"a":100.3,"b":3.25,"c":-3,"d":"00:00"})");

  printf("%s, %d checks\n", failed ? "FAILED" : "OK", checks);
  return failed ? 1 : 0;
}
