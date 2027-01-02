#include "z2s_lua_fields.h"

#if Z2S_ENABLE_LUA && !Z2S_LUA_LEAN

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

constexpr int DAY = 24 * 60;

bool alpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool digit(char c) { return c >= '0' && c <= '9'; }
bool blank(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

// Without half a letter at the end
void cutUtf8(char* s) {
  size_t n = strlen(s), i = n;
  while (i && (s[i - 1] & 0xC0) == 0x80) --i;
  if (!i) return;
  const uint8_t c = static_cast<uint8_t>(s[i - 1]);
  const size_t need = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
  if (n - (i - 1) < need) s[i - 1] = '\0';
}

struct Value {
  enum Kind : uint8_t { NIL, BOOL, NUMBER, TEXT, TABLE } kind = NIL;
  bool  yes = false;
  float num = 0;
  char  text[sizeof(LuaField::label)];         // cut when longer
};

struct Parser {
  const char* start;
  const char* p;
  LuaForm&    form;
  bool        failed = false;

  bool fail(const char* why) {
    if (failed) return false;
    failed = true;
    unsigned line = 1;
    for (const char* q = start; q < p; ++q) line += *q == '\n';
    snprintf(form.err, sizeof(form.err), "z2s.settings, line %u: %s", line, why);
    return false;
  }
  bool plain() { return fail("only plain values here"); }

  // [[text]] or [==[text]==]; out may be nullptr
  bool longText(char* out, size_t cap) {
    if (*p != '[') return false;
    const char* q = p + 1;
    size_t eq = 0;
    while (*q == '=') { ++q; ++eq; }
    if (*q != '[') return false;
    ++q;
    if (*q == '\r') ++q;
    if (*q == '\n') ++q;
    size_t n = 0;
    for (; *q; ++q) {
      if (*q == ']') {
        size_t k = 1;
        while (q[k] == '=') ++k;
        if (k == eq + 1 && q[k] == ']') { q += k + 1; break; }
      }
      if (out && n + 1 < cap) out[n++] = *q;
    }
    if (out) out[n] = '\0';
    p = q;
    return true;
  }

  void space() {                               // and comments
    for (;;) {
      while (blank(*p)) ++p;
      if (p[0] != '-' || p[1] != '-') return;
      p += 2;
      if (!longText(nullptr, 0)) while (*p && *p != '\n') ++p;
    }
  }

  // false = no text here (or its end is missing), p stays. An escape the
  // browser's form refuses too sets failed.
  bool quoted(char* out, size_t cap) {
    const char end = *p;
    if (end != '"' && end != '\'') return false;
    const char* q = p + 1;
    for (; *q != end; ++q) {
      if (*q == '\\' && q[1]) ++q;
      else if (!*q || *q == '\n') return false;
    }
    if (out) {
      size_t n = 0;
      for (const char* r = p + 1; r < q; ++r) {
        char c = *r;
        if (c == '\\') {
          c = *++r;
          if (c == 'n') c = '\n';
          else if (c == 't') c = '\t';
          else if (alpha(c) || digit(c)) { p = r; return fail("write the letter itself, not \\ and a code"); }
        }
        if (n + 1 < cap) out[n++] = c;
      }
      out[n] = '\0';
    }
    p = q + 1;
    return true;
  }

  bool word(const char* w) {
    const size_t n = strlen(w);
    if (strncmp(p, w, n) != 0 || alpha(p[n]) || digit(p[n])) return false;
    p += n;
    return true;
  }

  bool value(Value& v, int depth) {
    space();
    v.kind = Value::NIL;
    if (*p == '"' || *p == '\'') {
      if (!quoted(v.text, sizeof(v.text))) return plain();
      v.kind = Value::TEXT;
    } else if (longText(v.text, sizeof(v.text))) {
      v.kind = Value::TEXT;
    } else if (*p == '{') {
      if (!table(nullptr, depth + 1)) return false;
      v.kind = Value::TABLE;
    } else if (word("true") || word("false")) {
      v.kind = Value::BOOL;
      v.yes  = p[-2] == 'u';
    } else if (!word("nil")) {
      const char* q = p;
      const bool minus = *q == '-';
      if (minus) { ++q; while (blank(*q)) ++q; }
      if (!digit(*q) && !(*q == '.' && digit(q[1]))) return plain();
      char* end;
      const float x = strtof(q, &end);
      v.kind = Value::NUMBER;
      v.num  = minus ? -x : x;
      p = end;
    }
    if (v.kind == Value::TEXT) cutUtf8(v.text);
    space();
    return (*p && strchr(",;})]", *p)) || plain();
  }

  // One field: true = its description is complete
  struct Draft {
    LuaField f = {};
    char     type[12] = "";
    bool     tft = false, no_step = true, id_ok = false;
    Value    def;
  };

  void note(Draft& d, const char* key, const Value& v) {
    const bool text = v.kind == Value::TEXT, num = v.kind == Value::NUMBER;
    const bool yes  = v.kind != Value::NIL && !(v.kind == Value::BOOL && !v.yes);    // as in Lua
    if (!strcmp(key, "id") && text) {
      d.id_ok = v.text[0] && strlen(v.text) < sizeof(d.f.id);
      if (d.id_ok) strcpy(d.f.id, v.text);
    }
    else if (!strcmp(key, "label") && text)   strcpy(d.f.label, v.text);
    else if (!strcmp(key, "type") && text)    snprintf(d.type, sizeof(d.type), "%.11s", v.text);
    else if (!strcmp(key, "min") && num)      d.f.min = v.num;
    else if (!strcmp(key, "max") && num)      d.f.max = v.num;
    else if (!strcmp(key, "step") && num && v.num > 0) { d.f.step = v.num; d.no_step = false; }
    else if (!strcmp(key, "default"))         d.def = v;
    else if (!strcmp(key, "optional"))        d.f.optional = yes;
    else if (!strcmp(key, "tft"))             d.tft = yes;
  }

  void finish(Draft& d) {
    LuaField& f = d.f;
    if (!d.tft || !d.id_ok || form.count >= LuaForm::MAX) return;
    const Value& v = d.def;
    if (!strcmp(d.type, "number")) {
      f.type    = LUA_FIELD_NUMBER;
      f.has_def = v.kind == Value::NUMBER && v.num >= f.min && v.num <= f.max;
      f.def     = v.num;
      f.dec     = Z2S_luaDecimals(f.step);
    } else if (!strcmp(d.type, "switch")) {
      f.type    = LUA_FIELD_SWITCH;
      f.has_def = true;                        // empty means off
      f.def     = v.kind == Value::BOOL && v.yes;
    } else if (!strcmp(d.type, "time")) {
      f.type    = LUA_FIELD_TIME;
      const int m = v.kind == Value::TEXT ? Z2S_luaTimeMinutes(v.text) : -1;
      f.has_def = m >= 0;
      f.def     = m;
    } else {
      return;
    }
    if (!f.has_def) f.def = 0;
    f.known = f.has_def;
    f.value = f.def;
    if (!f.label[0]) strcpy(f.label, f.id);
    for (char* c = f.label; *c; ++c) if (*c == '\n' || *c == '\t') *c = ' ';
    form.field[form.count++] = f;
  }

  // on its own, so that nested tables don't need its stack
  __attribute__((noinline)) bool field() {
    Draft d;
    d.f.min  = -INFINITY;
    d.f.max  = INFINITY;
    d.f.step = 1;
    if (!table(&d, 1)) return false;
    space();
    if (!*p || !strchr(",;})]", *p)) return plain();
    finish(d);
    return true;
  }

  // p is at the '{'. d = the field it describes; depth 0 = the list of fields
  bool table(Draft* d, int depth) {
    if (depth > 8) return plain();
    ++p;
    for (;;) {
      space();
      if (*p == '}') { ++p; return true; }
      if (!*p) return fail("} is missing");
      char key[16] = "";
      if (alpha(*p)) {
        const char* q = p;
        while (alpha(*q) || digit(*q)) ++q;
        const size_t n = q - p;
        while (blank(*q)) ++q;
        if (*q == '=' && q[1] != '=') {
          if (n < sizeof(key)) { memcpy(key, p, n); key[n] = '\0'; }
          else                 strcpy(key, "?");
          p = q + 1;
        }
      } else if (*p == '[') {
        const char* q = p + 1;
        while (blank(*q)) ++q;
        if (*q == '"' || *q == '\'') {
          p = q;
          if (!quoted(key, sizeof(key))) return plain();
          if (!key[0]) strcpy(key, "?");
          while (blank(*p)) ++p;
          if (*p != ']') return plain();
          ++p;
          while (blank(*p)) ++p;
          if (*p != '=') return plain();
          ++p;
        }
      }
      space();
      if (depth == 0 && !key[0] && *p == '{') {
        if (!field()) return false;
      } else {
        Value v;
        if (!value(v, depth)) return false;
        if (d && key[0]) note(*d, key, v);
      }
      if (*p == ',' || *p == ';') ++p;
    }
  }

  void run() {
    for (;;) {
      space();
      if (!*p) return;
      if (quoted(nullptr, 0) || longText(nullptr, 0)) continue;
      if (!alpha(*p)) { ++p; continue; }
      const char* w = p;
      while (alpha(*p) || digit(*p)) ++p;
      if (p - w != 3 || memcmp(w, "z2s", 3) != 0) continue;
      const char* q = p;
      while (blank(*q)) ++q;
      if (*q != '.') continue;
      ++q;
      while (blank(*q)) ++q;
      const char* keep = p;
      p = q;
      if (!word("settings")) { p = keep; continue; }
      space();
      const bool bracket = *p == '(';
      if (bracket) ++p;
      space();
      if (*p == '{') { table(nullptr, 0); return; }
      if (bracket) { fail("write the fields directly in the call"); return; }
    }
  }
};

}  // namespace

// "HH:MM" -> minutes, -1 = not a time
int Z2S_luaTimeMinutes(const char* s) {
  if (!s || strlen(s) != 5 || !digit(s[0]) || !digit(s[1]) || s[2] != ':' || !digit(s[3]) || !digit(s[4])) return -1;
  const int h = (s[0] - '0') * 10 + s[1] - '0', m = (s[3] - '0') * 10 + s[4] - '0';
  return h < 24 && m < 60 ? h * 60 + m : -1;
}

uint8_t Z2S_luaDecimals(float v) {
  for (uint8_t d = 0; d < 3; ++d) {
    const float p = d == 0 ? 1 : d == 1 ? 10 : 100;
    if (std::fabs(v * p - std::round(v * p)) < 0.001f * p) return d;
  }
  return 3;
}

void Z2S_luaFormParse(const char* text, LuaForm& form) {
  form.count  = 0;
  form.err[0] = '\0';
  Parser ps{text, text, form};
  ps.run();
  if (ps.failed) form.count = 0;
}

bool Z2S_luaHasDisplayFields(const char* text) {
  if (!strstr(text, "tft") || !strstr(text, "settings")) return false;
  LuaForm* form = static_cast<LuaForm*>(malloc(sizeof(LuaForm)));   // too big for a stack
  if (!form) return false;
  Z2S_luaFormParse(text, *form);
  const bool any = form->count != 0;
  free(form);
  return any;
}

void Z2S_luaFieldStep(LuaField& f, int n) {
  float v;
  if (f.type == LUA_FIELD_SWITCH) {
    v = f.value == 0;
  } else if (f.type == LUA_FIELD_TIME) {
    v = f.known ? ((static_cast<int>(f.value) + n) % DAY + DAY) % DAY : 0;
  } else if (!f.known) {                       // the first tap: where to start
    v = f.min > 0 || f.max < 0 ? (std::isinf(f.min) ? f.max : f.min) : 0;
  } else {
    v = f.value + n * f.step;
    const float p = f.dec == 0 ? 1 : f.dec == 1 ? 10 : f.dec == 2 ? 100 : 1000;
    if (Z2S_luaDecimals(f.value) <= f.dec && std::fabs(v) < 1e6f) v = std::round(v * p) / p;
    if (v > f.max) v = f.max;
    if (v < f.min) v = f.min;
  }
  f.changed = f.changed || !f.known || v != f.value;
  f.known   = true;
  f.value   = v;
}

void Z2S_luaFieldClear(LuaField& f) {
  f.changed = f.changed || f.known != f.has_def || f.value != f.def;
  f.known   = f.has_def;
  f.value   = f.def;
}

#endif
