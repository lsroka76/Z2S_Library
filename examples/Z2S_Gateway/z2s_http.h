#pragma once

// HTTP/HTTPS client for Lua (z2s.http).
//
// Lua queues a request and gets an id at once. One worker task (created on
// demand; the S3 then keeps it, the C6 ends it) runs the requests one at a time and
// stores the result; the Lua engine then gets the gateway event
// Z2S_SUPLA_EVENT_ON_HTTP_DONE with the id in watch_slot and runs the
// script's callback (z2s_lua_bindings.cpp).
//
// HTTPS uses ESP_SSLClient (BearSSL, half duplex) with a 1 KB receive buffer
// (TLS max fragment length 1024), and a 16 KB one for servers that do not
// negotiate MFL (remembered per host). Certificates are only checked for
// requests with verify set (z2s_tls_verify.h); such a request never falls
// back to an unchecked connection.

#include <Arduino.h>
#include <Z2S_Lua_Config.h>

#if Z2S_ENABLE_LUA

#if CONFIG_SPIRAM
#define Z2S_HTTP_BIG 1
#else
#define Z2S_HTTP_BIG 0
#endif

constexpr uint8_t  Z2S_HTTP_MAX_PENDING   = Z2S_HTTP_BIG ? 8 : 4;    // queued + running + not yet delivered
constexpr uint8_t  Z2S_HTTP_MAX_PATHS     = Z2S_HTTP_BIG ? 64 : 8;    // json = {...}
constexpr size_t   Z2S_HTTP_URL_MAX       = 384;
constexpr size_t   Z2S_HTTP_HEADERS_MAX   = 768;  // user headers, formatted
constexpr size_t   Z2S_HTTP_REQ_BODY_MAX  = Z2S_HTTP_BIG ? 8192 : 2048;
constexpr size_t   Z2S_HTTP_BODY_MAX      = Z2S_HTTP_BIG ? 16384 : 2048;   // r.body
constexpr size_t   Z2S_HTTP_JSON_SRC_MAX  = Z2S_HTTP_BIG ? 49152 : 8192;   // parsed for json
constexpr size_t   Z2S_HTTP_STR_VALUE_MAX = Z2S_HTTP_BIG ? 512 : 256;  // string values in r.values
constexpr uint16_t Z2S_HTTP_ARRAY_MAX     = Z2S_HTTP_BIG ? 384 : 64;  // elements of an array value
#if Z2S_HTTP_BIG
// S3 with 8 MB of PSRAM: a request can ask for more with max_body
constexpr size_t   Z2S_HTTP_BODY_TOP      = 64 * 1024;    // r.body
constexpr size_t   Z2S_HTTP_JSON_SRC_TOP  = 768 * 1024;   // parsed for json
constexpr uint16_t Z2S_HTTP_ARRAY_TOP     = 1024;         // for every request there
size_t Z2S_httpBodyTop(bool json);   // the limits of this board
uint8_t Z2S_httpPathsTop();          // 16 with 2 MB of PSRAM
#endif
constexpr uint16_t Z2S_HTTP_TIMEOUT_DEF_S = 10;
constexpr uint16_t Z2S_HTTP_TIMEOUT_MAX_S = 30;
constexpr uint32_t Z2S_HTTP_RESULT_TTL_MS = 60000; // undelivered results are dropped

struct Z2S_HttpSpec {
  const char *url;
  uint8_t     method;        // z2s_http::Method
  const char *headers;       // "Name: value\r\n"..., may be nullptr
  size_t      headers_len;
  const char *body;          // may be nullptr
  size_t      body_len;
  uint16_t    timeout_s;
  const char *paths;         // "a.b\0c\0" (npaths entries), may be nullptr
  size_t      paths_len;
  uint8_t     npaths;
  bool        keep_body;     // with json paths: also return r.body
  bool        verify;        // check the server's certificate and host name
#if Z2S_HTTP_BIG
  uint32_t    max_body;      // 0 = the usual limit; cut to Z2S_httpBodyTop()
  bool        json_null;     // z2s.json.null, not false, for null in a list
  const char *save;          // "a.b\0key\0": store text a.b of the answer as key (nsave pairs)
  size_t      save_len;
  uint8_t     nsave;         // then r.body is never given, and verify is set
#endif
};

enum class Z2S_HttpValType : uint8_t { NIL = 0, BOOL, INT, NUMBER, STRING, ARRAY };

// Element of an array value (8 bytes; Lua numbers are 32-bit anyway)
struct Z2S_HttpItem {
  Z2S_HttpValType type;      // NIL = null, object or array
  union {
    bool        b;
    int32_t     i;
    float       f;
    const char *s;
  };
};

struct Z2S_HttpVal {
  Z2S_HttpValType type;
  bool            b;
  uint16_t        n;         // ARRAY: number of items
  int32_t         i;
  double          f;
  const char     *s;         // into the result's strings block
  const Z2S_HttpItem *items; // ARRAY: into the same block
};

struct Z2S_HttpResult {
  uint8_t      id;
  int16_t      status;       // 0 = no HTTP response
  bool         truncated;    // body cut at the limit
  bool         tls;
  uint16_t     tls_rx;       // 0, 1024 or 16384
  uint32_t     ms;           // duration
  uint32_t     body_total;   // bytes of body received, also past the limit
#if Z2S_HTTP_BIG
  bool         json_null;    // copied from the request
  bool         save_asked;   // the request had save
  bool         saved;        // all of it is in flash, read back
#endif
  char         err[96];      // "" = no error
  char        *body;         // nullptr when not kept
  size_t       body_len;
  uint8_t      nvals;
  const char  *paths;        // copy of the request paths (nvals entries)
  Z2S_HttpVal *vals;
};

// Lua worker task: validates and queues. Returns the id (1..255) or 0 with
// *err set (busy, no memory, bad request).
uint8_t Z2S_httpSubmit(const Z2S_HttpSpec &spec, const char **err);

// Lua worker task: takes the result of id (nullptr if gone). Free it with
// Z2S_httpFreeResult().
Z2S_HttpResult *Z2S_httpTake(uint8_t id);
void Z2S_httpFreeResult(Z2S_HttpResult *r);

// True while id is queued, running or waiting for delivery.
bool Z2S_httpPending(uint8_t id);

// Lua VM closed or replaced: results of its requests are dropped.
void Z2S_httpNewGeneration();

// Stats for the Lua tab / telnet: requests done, failed, worker stack min
// free (B, 0 = never ran).
struct Z2S_HttpStats {
  uint32_t done, failed, dropped;
  uint32_t stack_min_free;
  uint32_t heap_min_free;     // lowest internal free heap seen during a request
  uint8_t  pending;
};
void Z2S_httpGetStats(Z2S_HttpStats &out);

#endif  // Z2S_ENABLE_LUA
