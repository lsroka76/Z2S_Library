#include "z2s_lua_http.h"

#if Z2S_ENABLE_LUA

#include <cstring>

#include "z2s_http.h"
#include "z2s_http_core.h"
#include "z2s_lua_data.h"
#include "z2s_secrets_core.h"

/*****************************************************************************/
// z2s.http(url | {url=, method=, headers=, body=, timeout=, json=, keep_body=,
//           max_body=, json_null=, save=}, [callback]) -> id | nil, err
//
// Queues the request and returns at once; callback(r) runs later as an
// event with r = {id, status, ok, err, body, truncated, body_total, values, ms, tls,
// saved}.
// See docs/user-guide/lua-api.md.

namespace {

// registry key of the id -> callback table
char s_http_cb_key;
// metatable name of the result box (frees the C result if Lua errors out)
constexpr const char* HTTP_BOX_MT = "z2s.http_box";

constexpr size_t HTTP_SCRATCH = Z2S_HTTP_HEADERS_MAX +
                                Z2S_HTTP_MAX_PATHS * z2s_http::JSON_PATH_MAX;
#if Z2S_HTTP_BIG
constexpr size_t SAVE_SCRATCH = z2s_secrets::SAVE_MAX *
                                (z2s_http::JSON_PATH_MAX + z2s_secrets::NAME_MAX_LEN + 1);

// save = {["path in the answer"] = "key"} at the top of the stack -> pairs
// "path\0key\0" in spec. paths: the json paths, which must not ask for the same.
void readSave(lua_State* L, Z2S_HttpSpec& spec) {
  if (!lua_istable(L, -1))
    luaL_error(L, "z2s.http: save must be a table {field = \"key\"}");
  if (spec.keep_body) luaL_error(L, "z2s.http: save and keep_body don't go together");
  const int t = lua_gettop(L);
  char* buf = static_cast<char*>(lua_newuserdatauv(L, SAVE_SCRATCH, 0));   // freed by the GC
  size_t len = 0;
  lua_pushnil(L);
  while (lua_next(L, t) != 0) {
    size_t pl = 0, nl = 0;
    const char* path = lua_type(L, -2) == LUA_TSTRING ? lua_tolstring(L, -2, &pl) : "";
    const char* name = lua_type(L, -1) == LUA_TSTRING ? lua_tolstring(L, -1, &nl) : "";
    if (strlen(path) != pl || !z2s_http::jsonPathOk(path) || z2s_http::jsonStar(path))
      luaL_error(L, "z2s.http: save: bad field '%s'", path);
    if (!z2s_secrets::nameOk(name, nl))
      luaL_error(L, "z2s.http: save: '%s' needs the name of a stored key", path);
    if (spec.nsave >= z2s_secrets::SAVE_MAX)
      luaL_error(L, "z2s.http: save: at most %d fields", (int)z2s_secrets::SAVE_MAX);
    const char* p = buf;
    for (uint8_t k = 0; k < spec.nsave; k++) {
      p += strlen(p) + 1;
      if (!strcmp(p, name)) luaL_error(L, "z2s.http: save: key '%s' twice", name);
      p += strlen(p) + 1;
    }
    p = spec.paths;
    for (uint8_t k = 0; k < spec.npaths; k++) {
      if (!strcmp(p, path))
        luaL_error(L, "z2s.http: '%s' is saved, so the script can't read it with json", path);
      p += strlen(p) + 1;
    }
    memcpy(buf + len, path, pl + 1); len += pl + 1;
    memcpy(buf + len, name, nl + 1); len += nl + 1;
    spec.nsave++;
    lua_pop(L, 1);
  }
  if (!spec.nsave) luaL_error(L, "z2s.http: save is empty");
  spec.save     = buf;                        // stays on the stack
  spec.save_len = len;
}
#endif

// The id -> callback table, created on first use; left on the stack
void pushHttpCallbacks(lua_State* L) {
  if (lua_rawgetp(L, LUA_REGISTRYINDEX, &s_http_cb_key) != LUA_TTABLE) {
    lua_pop(L, 1);
    lua_createtable(L, 0, Z2S_HTTP_MAX_PENDING);
    lua_pushvalue(L, -1);
    lua_rawsetp(L, LUA_REGISTRYINDEX, &s_http_cb_key);
  }
}

int httpBoxGc(lua_State* L) {
  auto** pp = static_cast<Z2S_HttpResult**>(lua_touserdata(L, 1));
  if (pp && *pp) {
    Z2S_httpFreeResult(*pp);
    *pp = nullptr;
  }
  return 0;
}

}  // namespace

int Z2S_luaHttp(lua_State* L) {
  using namespace z2s_http;

  Z2S_HttpSpec spec{};
  spec.method    = GET;
  spec.timeout_s = Z2S_HTTP_TIMEOUT_DEF_S;

  const int cb_idx = 2;
  if (!lua_isnoneornil(L, cb_idx)) luaL_checktype(L, cb_idx, LUA_TFUNCTION);

  if (lua_type(L, 1) == LUA_TSTRING) {
    spec.url = lua_tostring(L, 1);
  } else {
    luaL_checktype(L, 1, LUA_TTABLE);
    // scratch for headers + paths in the arena: freed by the GC, also when
    // an argument error below throws
    char* scratch = static_cast<char*>(lua_newuserdatauv(L, HTTP_SCRATCH, 0));
    const int scratch_idx = lua_gettop(L);
    size_t hlen = 0;
    char* paths = scratch + Z2S_HTTP_HEADERS_MAX;
    size_t plen = 0;

    if (lua_getfield(L, 1, "url") != LUA_TSTRING)
      return luaL_error(L, "z2s.http: url must be a string");
    spec.url = lua_tostring(L, -1);          // stays on the stack
    const int url_idx = lua_gettop(L);
    (void)url_idx;

    if (lua_getfield(L, 1, "body") != LUA_TNIL) {
      if (lua_type(L, -1) != LUA_TSTRING)
        return luaL_error(L, "z2s.http: body must be a string");
      spec.body = lua_tolstring(L, -1, &spec.body_len);   // stays on the stack
      spec.method = POST;
    }

    if (lua_getfield(L, 1, "method") != LUA_TNIL) {
      const char* m = lua_tostring(L, -1);
      int mi = m ? methodFromName(m) : -1;
      if (mi < 0)
        return luaL_error(L, "z2s.http: method must be GET, POST, PUT, PATCH, DELETE or HEAD");
      spec.method = static_cast<uint8_t>(mi);
    }
    lua_pop(L, 1);

    if (lua_getfield(L, 1, "timeout") != LUA_TNIL) {
      lua_Integer t = lua_tointeger(L, -1);
      if (t < 1 || t > Z2S_HTTP_TIMEOUT_MAX_S)
        return luaL_error(L, "z2s.http: timeout must be 1..%d s", (int)Z2S_HTTP_TIMEOUT_MAX_S);
      spec.timeout_s = static_cast<uint16_t>(t);
    }
    lua_pop(L, 1);

#if Z2S_HTTP_BIG
    if (lua_getfield(L, 1, "max_body") != LUA_TNIL) {
      const lua_Integer n = lua_tointeger(L, -1);
      if (n < 1) return luaL_error(L, "z2s.http: max_body must be a number of bytes");
      spec.max_body = static_cast<uint32_t>(n);   // more than the board can: its limit
    }
    lua_pop(L, 1);

    lua_getfield(L, 1, "json_null");
    spec.json_null = lua_toboolean(L, -1);
    lua_pop(L, 1);
#endif

    lua_getfield(L, 1, "keep_body");
    spec.keep_body = lua_toboolean(L, -1);
    lua_pop(L, 1);

    // only true/false: verify = "false" or 0 would count as true in Lua, and
    // a typo here must never turn the check off
    if (lua_getfield(L, 1, "verify") != LUA_TNIL) {
      if (!lua_isboolean(L, -1))
        return luaL_error(L, "z2s.http: verify must be true or false");
      spec.verify = lua_toboolean(L, -1);
    }
    lua_pop(L, 1);

    if (lua_getfield(L, 1, "headers") != LUA_TNIL) {
      if (!lua_istable(L, -1)) return luaL_error(L, "z2s.http: headers must be a table");
      lua_pushnil(L);
      while (lua_next(L, -2) != 0) {
        if (lua_type(L, -2) != LUA_TSTRING ||
            (lua_type(L, -1) != LUA_TSTRING && lua_type(L, -1) != LUA_TNUMBER))
          return luaL_error(L, "z2s.http: headers must be name = \"value\" pairs");
        size_t nl, vl;
        const char* n = lua_tolstring(L, -2, &nl);
        lua_pushvalue(L, -1);                 // tolstring on a copy (numbers)
        const char* v = lua_tolstring(L, -1, &vl);
        if (!headerNameOk(n, nl) || !headerValueOk(v, vl))
          return luaL_error(L, "z2s.http: bad header '%s'", n);
        if (headerReserved(n, nl))
          return luaL_error(L, "z2s.http: header '%s' is set by the gateway", n);
        if (hlen + nl + vl + 4 > Z2S_HTTP_HEADERS_MAX)
          return luaL_error(L, "z2s.http: headers longer than %d B", (int)Z2S_HTTP_HEADERS_MAX);
        memcpy(scratch + hlen, n, nl); hlen += nl;
        scratch[hlen++] = ':'; scratch[hlen++] = ' ';
        memcpy(scratch + hlen, v, vl); hlen += vl;
        scratch[hlen++] = '\r'; scratch[hlen++] = '\n';
        lua_pop(L, 2);
      }
      spec.headers = scratch;
      spec.headers_len = hlen;
    }
    lua_pop(L, 1);

    int jt = lua_getfield(L, 1, "json");
    if (jt == LUA_TSTRING) {
      // one path
      lua_createtable(L, 1, 0);
      lua_insert(L, -2);
      lua_rawseti(L, -2, 1);
      jt = LUA_TTABLE;
    }
    if (jt == LUA_TTABLE) {
      lua_Integer n = luaL_len(L, -1);
#if Z2S_HTTP_BIG
      const int max_paths = Z2S_httpPathsTop();
#else
      constexpr int max_paths = Z2S_HTTP_MAX_PATHS;
#endif
      if (n < 1 || n > max_paths)
        return luaL_error(L, "z2s.http: json must list 1..%d paths", max_paths);
      for (lua_Integer k = 1; k <= n; k++) {
        lua_rawgeti(L, -1, k);
        size_t l;
        const char* path = lua_tolstring(L, -1, &l);
        if (lua_type(L, -1) != LUA_TSTRING || strlen(path) != l || !jsonPathOk(path))
          return luaL_error(L, "z2s.http: bad json path #%d", (int)k);
        memcpy(paths + plen, path, l + 1);
        plen += l + 1;
        lua_pop(L, 1);
      }
      spec.paths = paths;
      spec.paths_len = plen;
      spec.npaths = static_cast<uint8_t>(n);
    } else if (jt != LUA_TNIL) {
      return luaL_error(L, "z2s.http: json must be a path or a list of paths");
    }
    lua_pop(L, 1);
#if Z2S_HTTP_BIG
    if (lua_getfield(L, 1, "save") != LUA_TNIL) {
      readSave(L, spec);
      // an answer that comes too late is a lost token: wait as long as possible
      if (lua_getfield(L, 1, "timeout") == LUA_TNIL) spec.timeout_s = Z2S_HTTP_TIMEOUT_MAX_S;
      lua_pop(L, 1);
    } else {
      lua_pop(L, 1);
    }
#endif
    (void)scratch_idx;
  }

  if (spec.body_len > Z2S_HTTP_REQ_BODY_MAX)
    return luaL_error(L, "z2s.http: body longer than %d B", (int)Z2S_HTTP_REQ_BODY_MAX);
  {
    z2s_http::Url u;
    const char* uerr = nullptr;
    if (strlen(spec.url) >= Z2S_HTTP_URL_MAX)
      return luaL_error(L, "z2s.http: URL longer than %d B", (int)Z2S_HTTP_URL_MAX - 1);
    if (!z2s_http::parseUrl(spec.url, u, &uerr))
      return luaL_error(L, "z2s.http: %s", uerr);
    if (!u.tls && (z2s_secrets::hasPlaceholder(spec.url, strlen(spec.url)) ||
                   z2s_secrets::hasPlaceholder(spec.headers, spec.headers_len)))
      return luaL_error(L, "z2s.http: a stored key needs an https:// URL");
#if Z2S_HTTP_BIG
    if (spec.nsave && !u.tls)
      return luaL_error(L, "z2s.http: save needs an https:// URL");
    if (u.tls && z2s_secrets::hasPlaceholder(spec.body, spec.body_len) &&
        z2s_secrets::bodyEnc(spec.headers, spec.headers_len) == z2s_secrets::Enc::RAW)
      return luaL_error(L, "z2s.http: a stored key in the body needs the Content-Type header "
                           "application/json or application/x-www-form-urlencoded");
#endif
    if (spec.verify && !u.tls)
      return luaL_error(L, "z2s.http: verify needs an https:// URL");
  }

  // callbacks of requests that will never be delivered (dropped results)
  pushHttpCallbacks(L);
  const int cbt = lua_gettop(L);
  lua_pushnil(L);
  while (lua_next(L, cbt) != 0) {
    lua_pop(L, 1);
    lua_Integer id = lua_tointeger(L, -1);
    if (!Z2S_httpPending(static_cast<uint8_t>(id))) {
      lua_pushvalue(L, -1);
      lua_pushnil(L);
      lua_rawset(L, cbt);   // clearing a field while traversing is allowed
    }
  }

  const char* err = nullptr;
  uint8_t id = Z2S_httpSubmit(spec, &err);

  // (if storing the callback runs out of memory, the request still runs and
  // its result is dropped on delivery)
  if (id && !lua_isnoneornil(L, cb_idx)) {
    lua_pushvalue(L, cb_idx);
    lua_rawseti(L, cbt, id);
  }

  if (!id) {
    luaL_pushfail(L);
    lua_pushstring(L, err ? err : "failed");
    return 2;
  }
  lua_pushinteger(L, id);
  return 1;
}

// r.body is the one big allocation of a result (up to 2 KB on C6, 16 or
// 64 KB on S3). Pushed in a protected call: if it doesn't fit (fragmented lean arena)
// the callback still runs, with ok = false and err saying why.
static int pushBodyP(lua_State* L) {
  auto* r = static_cast<Z2S_HttpResult*>(lua_touserdata(L, 1));
  lua_pushlstring(L, r->body, r->body_len);
  return 1;
}

static bool pushBody(lua_State* L, Z2S_HttpResult* r) {
  for (int attempt = 0; attempt < 2; attempt++) {
    lua_pushcfunction(L, pushBodyP);
    lua_pushlightuserdata(L, r);
    if (lua_pcall(L, 1, 1, 0) == LUA_OK) return true;
    lua_pop(L, 1);                          // error object
    if (attempt == 0) lua_gc(L, LUA_GCCOLLECT);
  }
  return false;
}

bool Z2S_luaHttpDispatch(lua_State* L, uint8_t id, Z2S_HttpResult** result) {
  // The caller owns *result until the box below holds it: an out-of-memory
  // error before that leaves it to the caller, after that to the GC.
  auto** box = static_cast<Z2S_HttpResult**>(lua_newuserdatauv(L, sizeof(Z2S_HttpResult*), 0));
  *box = nullptr;
  if (luaL_newmetatable(L, HTTP_BOX_MT)) {
    lua_pushcfunction(L, httpBoxGc);
    lua_setfield(L, -2, "__gc");
  }
  lua_setmetatable(L, -2);
  *box = *result;
  *result = nullptr;
  Z2S_HttpResult* r = *box;

  pushHttpCallbacks(L);
  lua_rawgeti(L, -1, id);                   // callback or nil
  lua_pushnil(L);
  lua_rawseti(L, -3, id);

  if (!r || !lua_isfunction(L, -1)) {
    // no callback (or an old VM's id): drop the result now
    Z2S_httpFreeResult(r);
    *box = nullptr;
    lua_pop(L, 3);                          // nil/cb, table, box
    return false;
  }

  lua_createtable(L, 0, 10);
  lua_pushinteger(L, r->id);        lua_setfield(L, -2, "id");
  lua_pushinteger(L, r->status);    lua_setfield(L, -2, "status");
  bool ok = !r->err[0] && r->status >= 200 && r->status < 300;
  lua_pushboolean(L, ok);           lua_setfield(L, -2, "ok");
  if (r->err[0]) { lua_pushstring(L, r->err); lua_setfield(L, -2, "err"); }
  lua_pushinteger(L, (lua_Integer)r->ms); lua_setfield(L, -2, "ms");
  lua_pushboolean(L, r->tls);       lua_setfield(L, -2, "tls");
#if Z2S_HTTP_BIG
  lua_pushinteger(L, (lua_Integer)r->body_total); lua_setfield(L, -2, "body_total");
  if (r->save_asked) { lua_pushboolean(L, r->saved); lua_setfield(L, -2, "saved"); }
#endif
  if (r->body) {
    if (pushBody(L, r)) {
      lua_setfield(L, -2, "body");
      lua_pushboolean(L, r->truncated);     lua_setfield(L, -2, "truncated");
    } else {
      lua_pushboolean(L, false);            lua_setfield(L, -2, "ok");
      lua_pushfstring(L, "low Lua memory: body (%d B) dropped", (int)r->body_len);
      lua_setfield(L, -2, "err");
    }
  }
  if (r->nvals && r->vals && r->paths) {
    lua_createtable(L, 0, r->nvals);
    const char* p = r->paths;
    for (uint8_t k = 0; k < r->nvals; k++) {
      const Z2S_HttpVal& v = r->vals[k];
      switch (v.type) {
        case Z2S_HttpValType::BOOL:   lua_pushboolean(L, v.b); break;
        case Z2S_HttpValType::INT:    lua_pushinteger(L, v.i); break;
        case Z2S_HttpValType::NUMBER: lua_pushnumber(L, (lua_Number)v.f); break;
        case Z2S_HttpValType::STRING: lua_pushstring(L, v.s); break;
        case Z2S_HttpValType::ARRAY:
          lua_createtable(L, v.n, 0);
          for (uint16_t m = 0; m < v.n; m++) {
            const Z2S_HttpItem& t = v.items[m];
            switch (t.type) {
              case Z2S_HttpValType::BOOL:   lua_pushboolean(L, t.b); break;
              case Z2S_HttpValType::INT:    lua_pushinteger(L, t.i); break;
              case Z2S_HttpValType::NUMBER: lua_pushnumber(L, (lua_Number)t.f); break;
              case Z2S_HttpValType::STRING: lua_pushstring(L, t.s); break;
              // null: false, so the list has no holes and #list is right
              default:
#if Z2S_HTTP_BIG
                if (r->json_null) { Z2S_luaPushJsonNull(L); break; }
#endif
                lua_pushboolean(L, 0); break;
            }
            lua_rawseti(L, -2, m + 1);
          }
          break;
        default:                      lua_pushnil(L); break;
      }
      lua_setfield(L, -2, p);
      p += strlen(p) + 1;
    }
    lua_setfield(L, -2, "values");
  }

  // the table holds copies: free the C result before the callback runs
  Z2S_httpFreeResult(r);
  *box = nullptr;

  // stack: box, cb table, callback, result table
  lua_call(L, 1, 0);                        // callback(r)
  lua_pop(L, 2);                            // cb table, box
  return true;
}

// z2s.urlencode(s) -> percent-encoded s (RFC 3986 unreserved kept)
int Z2S_luaUrlencode(lua_State* L) {
  size_t n;
  const char* s = luaL_checklstring(L, 1, &n);
  luaL_Buffer b;
  size_t need = z2s_http::urlEncode(s, n, nullptr, 0);
  char* out = luaL_buffinitsize(L, &b, need + 1);
  z2s_http::urlEncode(s, n, out, need + 1);
  luaL_pushresultsize(&b, need);
  return 1;
}

#endif  // Z2S_ENABLE_LUA
