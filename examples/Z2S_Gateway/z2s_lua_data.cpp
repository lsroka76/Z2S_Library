#include "z2s_lua_data.h"

#if Z2S_ENABLE_LUA && !Z2S_LUA_LEAN

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <esp_heap_caps.h>

#include "z2s_lua_storage.h"

/*****************************************************************************/
// JSON
//
// The decoder builds the Lua values directly from the text and the encoder
// writes into memory it is given, so nothing is left behind when Lua runs out
// of memory halfway and jumps out of these functions.
/*****************************************************************************/

namespace {

constexpr int    MAX_DEPTH  = 16;           // as for the json paths of z2s.http
constexpr size_t ENCODE_MAX = 64 * 1024;

char s_array_mt;    // registry key of the metatable that marks an array

void pushArrayMt(lua_State* L) {
  if (lua_rawgetp(L, LUA_REGISTRYINDEX, &s_array_mt) == LUA_TTABLE) return;
  lua_pop(L, 1);
  lua_createtable(L, 0, 0);
  lua_pushvalue(L, -1);
  lua_rawsetp(L, LUA_REGISTRYINDEX, &s_array_mt);
}

/*---------------------------------------------------------------------------*/
// Text -> Lua

struct Decoder {
  lua_State*  L;
  const char* p;
  const char* end;        // *end is '\0'
  const char* err;

  bool fail(const char* e) { err = e; return false; }

  void space() {
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) ++p;
  }

  bool word(const char* w, size_t n) {
    if (static_cast<size_t>(end - p) < n || memcmp(p, w, n) != 0) return fail("unexpected text");
    p += n;
    return true;
  }

  static bool digit(char c) { return c >= '0' && c <= '9'; }

  bool number() {
    const char* const start = p;
    const bool neg = *p == '-';
    if (neg) ++p;
    if (!digit(*p)) return fail("bad number");
    int64_t v = 0;
    bool    integer = true;
    if (*p == '0') {
      ++p;
    } else {
      for (; digit(*p); ++p) {
        if (v <= INT32_MAX) v = v * 10 + (*p - '0');
        else                integer = false;            // too big: a float
      }
    }
    if (digit(*p)) return fail("bad number");            // 012
    if (*p == '.') {
      integer = false;
      if (!digit(*++p)) return fail("bad number");
      while (digit(*p)) ++p;
    }
    if (*p == 'e' || *p == 'E') {
      integer = false;
      ++p;
      if (*p == '+' || *p == '-') ++p;
      if (!digit(*p)) return fail("bad number");
      while (digit(*p)) ++p;
    }
    if (neg) v = -v;
    if (integer && v >= INT32_MIN && v <= INT32_MAX)
      lua_pushinteger(L, static_cast<lua_Integer>(v));
    else
      lua_pushnumber(L, static_cast<lua_Number>(strtof(start, nullptr)));
    return true;
  }

  static int hex4(const char* s) {
    int v = 0;
    for (int i = 0; i < 4; ++i) {
      const char c = s[i];               // stops at the final '\0'
      int d;
      if (digit(c))                  d = c - '0';
      else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
      else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
      else return -1;
      v = v * 16 + d;
    }
    return v;
  }

  static char* utf8(char* o, uint32_t c) {
    if (c < 0x80) {
      *o++ = static_cast<char>(c);
    } else if (c < 0x800) {
      *o++ = static_cast<char>(0xC0 | (c >> 6));
      *o++ = static_cast<char>(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
      *o++ = static_cast<char>(0xE0 | (c >> 12));
      *o++ = static_cast<char>(0x80 | ((c >> 6) & 0x3F));
      *o++ = static_cast<char>(0x80 | (c & 0x3F));
    } else {
      *o++ = static_cast<char>(0xF0 | (c >> 18));
      *o++ = static_cast<char>(0x80 | ((c >> 12) & 0x3F));
      *o++ = static_cast<char>(0x80 | ((c >> 6) & 0x3F));
      *o++ = static_cast<char>(0x80 | (c & 0x3F));
    }
    return o;
  }

  // A text with escapes, s..close already checked for the closing quote. Not
  // inlined: luaL_Buffer is big, and the functions around it are recursive.
  __attribute__((noinline)) bool escaped(const char* s, const char* close) {
    luaL_Buffer b;
    char* const out = luaL_buffinitsize(L, &b, static_cast<size_t>(close - s));  // never gets longer
    char* o = out;
    while (s < close) {
      if (*s != '\\') { *o++ = *s++; continue; }
      const char c = s[1];
      s += 2;
      switch (c) {
        case '"': case '\\': case '/': *o++ = c; break;
        case 'b': *o++ = '\b'; break;
        case 'f': *o++ = '\f'; break;
        case 'n': *o++ = '\n'; break;
        case 'r': *o++ = '\r'; break;
        case 't': *o++ = '\t'; break;
        case 'u': {
          const int u = hex4(s);
          if (u < 0) return fail("bad \\u in a text");
          s += 4;
          uint32_t cp = static_cast<uint32_t>(u);
          if (u >= 0xD800 && u < 0xE000) {
            const int lo = (u < 0xDC00 && s[0] == '\\' && s[1] == 'u') ? hex4(s + 2) : -1;
            if (lo >= 0xDC00 && lo < 0xE000) {
              cp = 0x10000 + ((cp - 0xD800) << 10) + static_cast<uint32_t>(lo - 0xDC00);
              s += 6;
            } else {
              cp = 0xFFFD;                             // half a character
            }
          }
          o = utf8(o, cp);
          break;
        }
        default: return fail("bad escape in a text");
      }
    }
    luaL_pushresultsize(&b, static_cast<size_t>(o - out));
    return true;
  }

  bool string() {
    const char* const start = ++p;
    bool plain = true;
    for (; p < end && *p != '"'; ++p) {
      if (static_cast<uint8_t>(*p) < 0x20) return fail("control character in a text");
      if (*p == '\\') {
        plain = false;
        if (++p >= end) break;
      }
    }
    if (p >= end) return fail("text without an end");
    const char* const close = p++;
    if (!plain) return escaped(start, close);
    lua_pushlstring(L, start, static_cast<size_t>(close - start));
    return true;
  }

  bool array(int depth) {
    lua_createtable(L, 0, 0);
    pushArrayMt(L);
    lua_setmetatable(L, -2);
    ++p;
    space();
    if (*p == ']') { ++p; return true; }
    for (lua_Integer i = 1;; ++i) {
      if (!value(depth)) return false;
      lua_rawseti(L, -2, i);
      space();
      if (*p == ',') { ++p; continue; }
      if (*p == ']') { ++p; return true; }
      return fail("expected , or ]");
    }
  }

  bool object(int depth) {
    lua_createtable(L, 0, 0);
    ++p;
    space();
    if (*p == '}') { ++p; return true; }
    for (;;) {
      space();
      if (*p != '"') return fail("expected a name in quotes");
      if (!string()) return false;
      space();
      if (*p != ':') return fail("expected :");
      ++p;
      if (!value(depth)) return false;
      if (lua_touserdata(L, -1) == &Z2S_luaJsonNullKey) {   // null: no such field
        lua_pop(L, 1);
        lua_pushnil(L);
      }
      lua_rawset(L, -3);
      space();
      if (*p == ',') { ++p; continue; }
      if (*p == '}') { ++p; return true; }
      return fail("expected , or }");
    }
  }

  // leaves one value on the stack; after false the stack holds anything
  bool value(int depth) {
    space();
    if (p >= end) return fail("the text ends too early");
    switch (*p) {
      case '{':
      case '[':
        if (depth >= MAX_DEPTH) return fail("nested too deep");
        luaL_checkstack(L, 6, "json");
        return *p == '{' ? object(depth + 1) : array(depth + 1);
      case '"': return string();
      case 't': if (!word("true", 4)) return false;  lua_pushboolean(L, 1); return true;
      case 'f': if (!word("false", 5)) return false; lua_pushboolean(L, 0); return true;
      case 'n': if (!word("null", 4)) return false;  Z2S_luaPushJsonNull(L); return true;
      default:
        return digit(*p) || *p == '-' ? number() : fail("unexpected character");
    }
  }
};

int l_decode(lua_State* L) {
  if (lua_isnoneornil(L, 1)) {               // r.body of a request that failed
    lua_pushnil(L);
    lua_pushliteral(L, "json: no text");
    return 2;
  }
  size_t      len;
  const char* text = luaL_checklstring(L, 1, &len);
  lua_settop(L, 1);
  Decoder d = {L, text, text + len, nullptr};
  if (len >= 3 && memcmp(text, "\xEF\xBB\xBF", 3) == 0) d.p += 3;
  bool ok = d.value(0);
  if (ok) {
    d.space();
    if (d.p < d.end) ok = d.fail("text after the end");
  }
  if (ok) return 1;
  lua_settop(L, 1);
  lua_pushnil(L);
  lua_pushfstring(L, "json: %s at byte %d", d.err, static_cast<int>(d.p - text) + 1);
  return 2;
}

/*---------------------------------------------------------------------------*/
// Lua -> text. Never raises a Lua error and never allocates Lua memory (apart
// from the stack, which only fails), so it may write into any buffer.

struct Encoder {
  lua_State*  L;
  char*       dst;        // nullptr: only count
  size_t      cap;
  size_t      n;
  const char* err;

  bool fail(const char* e) { err = e; return false; }

  bool put(const char* s, size_t len) {
    if (len > cap - n) return fail("too long");
    if (dst) memcpy(dst + n, s, len);
    n += len;
    return true;
  }
  bool put(char c) { return put(&c, 1); }

  bool string(const char* s, size_t len) {
    if (!put('"')) return false;
    size_t from = 0;                          // copied in runs
    for (size_t i = 0; i < len; ++i) {
      const uint8_t c = static_cast<uint8_t>(s[i]);
      if (c >= 0x20 && c != '"' && c != '\\') continue;
      if (!put(s + from, i - from)) return false;
      from = i + 1;
      char   e[8];
      size_t k = 2;
      e[0] = '\\';
      switch (c) {
        case '"':  e[1] = '"';  break;
        case '\\': e[1] = '\\'; break;
        case '\n': e[1] = 'n';  break;
        case '\r': e[1] = 'r';  break;
        case '\t': e[1] = 't';  break;
        default:   k = static_cast<size_t>(snprintf(e, sizeof(e), "\\u%04x", c)); break;
      }
      if (!put(e, k)) return false;
    }
    return put(s + from, len - from) && put('"');
  }

  __attribute__((noinline)) bool number(int idx) {
    char b[24];
    int  k;
    if (lua_isinteger(L, idx)) {
      k = snprintf(b, sizeof(b), "%ld", static_cast<long>(lua_tointeger(L, idx)));
    } else {
      const float f = static_cast<float>(lua_tonumber(L, idx));
      if (!(f - f == 0)) return fail("a number is infinite or not a number");
      // the shortest text that gives the same float: 4.31, not 4.30999994
      for (int prec = 6;; ++prec) {
        k = snprintf(b, sizeof(b), "%.*g", prec, static_cast<double>(f));
        if (prec >= 9 || strtof(b, nullptr) == f) break;
      }
      if (!strpbrk(b, ".e")) {                // stays a float when it is read back
        b[k++] = '.';
        b[k++] = '0';
      }
    }
    return put(b, static_cast<size_t>(k));
  }

  bool isMarkedArray(int idx) {
    if (!lua_getmetatable(L, idx)) return false;
    lua_rawgetp(L, LUA_REGISTRYINDEX, &s_array_mt);
    const bool yes = lua_istable(L, -1) && lua_rawequal(L, -1, -2);
    lua_pop(L, 2);
    return yes;
  }

  bool table(int idx, int depth) {
    if (depth >= MAX_DEPTH) return fail("nested too deep, or a table inside itself");
    if (!lua_checkstack(L, 6)) return fail("out of memory");
    const bool  marked = isMarkedArray(idx);
    lua_Integer ints = 0, max = 0;
    bool        texts = false;
    lua_pushnil(L);
    while (lua_next(L, idx) != 0) {
      lua_pop(L, 1);
      if (lua_isinteger(L, -1) && lua_tointeger(L, -1) >= 1) {
        ints++;
        if (lua_tointeger(L, -1) > max) max = lua_tointeger(L, -1);
      } else if (lua_type(L, -1) == LUA_TSTRING) {
        texts = true;
      } else {
        lua_pop(L, 1);
        return fail("a key is not a text or 1, 2, 3...");
      }
    }
    if (texts && (ints || marked)) return fail("a table has both list items and named fields");
    if (max != ints) return fail("a list has gaps (use text keys: t[tostring(n)])");

    if (ints || marked) {
      if (!put('[')) return false;
      for (lua_Integer i = 1; i <= ints; ++i) {
        if (i > 1 && !put(',')) return false;
        lua_rawgeti(L, idx, i);
        const bool ok = value(lua_gettop(L), depth + 1);
        lua_pop(L, 1);
        if (!ok) return false;
      }
      return put(']');
    }
    if (!put('{')) return false;
    bool first = true;
    lua_pushnil(L);
    while (lua_next(L, idx) != 0) {
      size_t      len;
      const char* key = lua_tolstring(L, -2, &len);   // is a string: not converted
      const bool ok = (first || put(',')) && string(key, len) && put(':') &&
                      value(lua_gettop(L), depth + 1);
      first = false;
      lua_pop(L, 1);
      if (!ok) { lua_pop(L, 1); return false; }
    }
    return put('}');
  }

  bool value(int idx, int depth) {
    switch (lua_type(L, idx)) {
      case LUA_TBOOLEAN: return lua_toboolean(L, idx) ? put("true", 4) : put("false", 5);
      case LUA_TNUMBER:  return number(idx);
      case LUA_TSTRING: {
        size_t      len;
        const char* s = lua_tolstring(L, idx, &len);
        return string(s, len);
      }
      case LUA_TTABLE:   return table(idx, depth);
      case LUA_TNIL:     return put("null", 4);
      default:
        if (lua_touserdata(L, idx) == &Z2S_luaJsonNullKey) return put("null", 4);
        return fail("only numbers, texts, true/false and tables can be written");
    }
  }
};

int l_encode(lua_State* L) {
  luaL_checkany(L, 1);
  lua_settop(L, 1);
  Encoder e = {L, nullptr, ENCODE_MAX, 0, nullptr};
  if (!e.value(1, 0)) {
    lua_pushnil(L);
    lua_pushfstring(L, "json: %s", e.err);
    return 2;
  }
  luaL_Buffer  b;
  const size_t n = e.n;
  e.dst = luaL_buffinitsize(L, &b, n);
  e.cap = n;
  e.n   = 0;
  if (!e.value(1, 0) || e.n != n) return luaL_error(L, "json: %s", e.err ? e.err : "changed");
  luaL_pushresultsize(&b, n);
  return 1;
}

int l_array(lua_State* L) {
  if (lua_isnoneornil(L, 1)) {
    lua_settop(L, 0);
    lua_createtable(L, 0, 0);
  } else {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_settop(L, 1);
    if (lua_getmetatable(L, 1)) {
      pushArrayMt(L);
      luaL_argcheck(L, lua_rawequal(L, -1, -2), 1, "the table has a metatable");
      lua_settop(L, 1);
    }
  }
  pushArrayMt(L);
  lua_setmetatable(L, 1);
  return 1;
}

/*****************************************************************************/
// z2s.storage
/*****************************************************************************/

using Z2S_LuaStorage::Type;

// One value on its way in or out; used by the Lua task only. Not on its stack,
// and not Lua memory: nothing is lost if Lua runs out of memory.
char* s_value = nullptr;

bool valueBuf() {
  if (!s_value)
    s_value = static_cast<char*>(heap_caps_malloc(Z2S_LuaStorage::MAX_BYTES + 1,
                                                  Z2S_LUA_MALLOC_CAPS));
  return s_value != nullptr;
}

// The bank of the calling script: a merged script gets its own functions with
// the number as upvalue, the first script has the plain ones (nil = 0).
uint8_t bank(lua_State* L) {
  return static_cast<uint8_t>(lua_tointeger(L, lua_upvalueindex(1)));
}

const char* checkKey(lua_State* L, size_t& len) {
  const char* key = luaL_checklstring(L, 1, &len);
  luaL_argcheck(L, len >= 1 && len <= Z2S_LuaStorage::KEY_MAX, 1, "a key has 1 to 32 bytes");
  return key;
}

int l_get(lua_State* L) {
  size_t      key_len;
  const char* key = checkKey(L, key_len);
  lua_settop(L, 2);                          // the default, or nil
  size_t     len = 0;
  const Type t = valueBuf() ? Z2S_LuaStorage::get(key, key_len, s_value, len, bank(L)) : Type::NONE;
  switch (t) {
    case Type::BOOL:
      lua_pushboolean(L, s_value[0]);
      break;
    case Type::INT: {
      int32_t v;
      memcpy(&v, s_value, sizeof(v));
      lua_pushinteger(L, static_cast<lua_Integer>(v));
      break;
    }
    case Type::FLOAT: {
      float v;
      memcpy(&v, s_value, sizeof(v));
      lua_pushnumber(L, static_cast<lua_Number>(v));
      break;
    }
    case Type::TEXT:
      lua_pushlstring(L, s_value, len);
      break;
    case Type::JSON: {
      s_value[len] = '\0';
      Decoder d = {L, s_value, s_value + len, nullptr};
      if (!d.value(0)) lua_settop(L, 2);     // can't happen: the file has a checksum
      break;
    }
    default: break;                          // the default is on top
  }
  return 1;
}

int setFailed(lua_State* L, const char* err) {
  lua_pushboolean(L, 0);
  lua_pushfstring(L, "storage: %s", err);
  return 2;
}

int l_set(lua_State* L) {
  size_t      key_len;
  const char* key = checkKey(L, key_len);
  luaL_checkany(L, 2);
  lua_settop(L, 2);
  if (!valueBuf()) return setFailed(L, "out of memory");

  Type        t    = Type::NONE;
  const void* data = s_value;
  size_t      len  = 0;
  switch (lua_type(L, 2)) {
    case LUA_TNIL: break;
    case LUA_TBOOLEAN:
      t = Type::BOOL;
      s_value[0] = static_cast<char>(lua_toboolean(L, 2));
      len = 1;
      break;
    case LUA_TNUMBER:
      if (lua_isinteger(L, 2)) {
        const int32_t v = static_cast<int32_t>(lua_tointeger(L, 2));
        t = Type::INT;
        memcpy(s_value, &v, len = sizeof(v));
      } else {
        const float v = static_cast<float>(lua_tonumber(L, 2));
        t = Type::FLOAT;
        memcpy(s_value, &v, len = sizeof(v));
      }
      break;
    case LUA_TSTRING:
      t    = Type::TEXT;
      data = lua_tolstring(L, 2, &len);
      break;
    case LUA_TTABLE: {
      Encoder e = {L, s_value, Z2S_LuaStorage::MAX_BYTES, 0, nullptr};
      if (!e.value(2, 0)) return setFailed(L, e.err);
      t   = Type::JSON;
      len = e.n;
      break;
    }
    default:
      return setFailed(L, "only numbers, texts, true/false and tables can be stored");
  }
  if (const char* err = Z2S_LuaStorage::set(key, key_len, t, data, len, bank(L)))
    return setFailed(L, err);
  lua_pushboolean(L, 1);
  return 1;
}

// The file is written when this handler has ended, so the time it takes does
// not count against the script.
int l_save(lua_State* L) {
  Z2S_LuaStorage::saveSoon(bank(L));
  lua_pushboolean(L, 1);
  return 1;
}

constexpr luaL_Reg JSON_FUNCS[] = {
  {"encode", l_encode}, {"decode", l_decode}, {"array", l_array}, {nullptr, nullptr}
};
constexpr luaL_Reg STORAGE_FUNCS[] = {
  {"get", l_get}, {"set", l_set}, {"save", l_save}, {nullptr, nullptr}
};

void newLib(lua_State* L, const luaL_Reg* funcs) {
#if Z2S_LUA_LAZY_LIBS
  z2s_lua_lazy_newlib(L, funcs, 1);
#else
  lua_createtable(L, 0, 4);
  luaL_setfuncs(L, funcs, 0);
#endif
}

}  // namespace

bool Z2S_luaJsonDecode(lua_State* L, const char* text, size_t len) {
  const int top = lua_gettop(L);
  Decoder   d   = {L, text, text + len, nullptr};
  if (d.value(0)) {
    d.space();
    if (d.p == d.end) return true;
  }
  lua_settop(L, top);
  return false;
}

void Z2S_luaPushStorage(lua_State* L, uint8_t bank) {
  luaL_checkstack(L, 2, nullptr);
  lua_createtable(L, 0, 3);
  lua_pushinteger(L, bank);
  luaL_setfuncs(L, STORAGE_FUNCS, 1);
}

void Z2S_luaAddDataLibs(lua_State* L) {
  newLib(L, JSON_FUNCS);
  Z2S_luaPushJsonNull(L);
  lua_setfield(L, -2, "null");
  lua_setfield(L, -2, "json");
  newLib(L, STORAGE_FUNCS);
  lua_setfield(L, -2, "storage");
  Z2S_luaAddSettings(L, 0);
}

#endif
