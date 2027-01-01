#include "z2s_http.h"

#if Z2S_ENABLE_LUA

#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <WiFi.h>
#include <errno.h>
#include <memory>
#include <lwip/netdb.h>
#include <lwip/sockets.h>

#include <Z2S_ssl_client.h>

#include <ArduinoJson.h>

#include <Z2S_custom_actions_events.h>
#include <Z2S_control/Z2S_local_action_handlers.h>

#include "z2s_http_core.h"
#include "z2s_lua_engine.h"
#include "z2s_lua_library.h"
#include "z2s_task_end.h"
#include "z2s_tls_verify.h"
#include "z2s_secrets.h"
#include "z2s_secrets_core.h"

using namespace z2s_http;

/*****************************************************************************/

namespace {

// The deepest path is the signature check of a certificate: about 6.6 KB used with
// SolarEdge, and a P-384 ECDSA signature needs about 1.1 KB more than an RSA one.
constexpr uint32_t WORKER_STACK      = 10240;
constexpr uint16_t TLS_RX_SMALL      = 1024;
constexpr uint16_t TLS_RX_BIG        = 16384;
constexpr uint16_t TLS_TX            = 512;
// BearSSL half duplex: one buffer of max(rx, tx) + 325 B, + engine ~3.4 KB
constexpr size_t   TLS_SMALL_BLOCK   = TLS_RX_SMALL + 325 + 64;
constexpr size_t   TLS_BIG_BLOCK     = TLS_RX_BIG + 325 + 64;
constexpr size_t   TLS_CTX_BYTES     = 4096;
constexpr size_t   TLS_VERIFY_BYTES  = 3200;  // validator context, only with verify
constexpr uint8_t  MAX_REDIRECTS     = 3;
constexpr uint8_t  BIG_HOSTS         = 4;
#if Z2S_HTTP_BIG
constexpr size_t   SAVE_FS_FREE      = 32 * 1024;   // the new keys file next to the old one
#endif

struct Req {
  uint8_t  id;
  uint8_t  gen;
  uint8_t  method;
  uint8_t  npaths;
  bool     keep_body;
  bool     verify;
  bool     keys;        // {{name}} in the URL or a header: verify is set too
#if Z2S_HTTP_BIG
  uint32_t max_body;    // limits of this request: what is received,
  uint32_t keep_max;    // and how much of it r.body gets
  bool     json_null;
  uint8_t  nsave;       // fields of the answer to store as keys
  z2s_secrets::Enc body_enc;   // RAW: no {{name}} in the body
  uint16_t save_len;
#endif
  uint16_t timeout_s;
  uint16_t url_len, headers_len, body_len, paths_len;
  char     data[1];   // url \0 headers body paths save (allocated longer)

  const char *url() const     { return data; }
  const char *headers() const { return data + url_len + 1; }
  const char *body() const    { return headers() + headers_len; }
  const char *paths() const   { return body() + body_len; }
#if Z2S_HTTP_BIG
  const char *save() const    { return paths() + paths_len; }
#endif
};

portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

Req            *s_queue[Z2S_HTTP_MAX_PENDING];
uint8_t         s_q_head = 0, s_q_count = 0;
uint8_t         s_running_id = 0;          // 0 = none
Z2S_HttpResult *s_results[Z2S_HTTP_MAX_PENDING];
uint32_t        s_result_ms[Z2S_HTTP_MAX_PENDING];
uint8_t         s_result_gen[Z2S_HTTP_MAX_PENDING];
bool            s_worker_running = false;
#if Z2S_HTTP_BIG
// The S3 keeps the task once it was started: a script that answers one response
// with the next request would end and start a task every time (see also
// z2s_task_end.h).
TaskHandle_t    s_worker = nullptr;
#endif
uint8_t         s_next_id = 1;
volatile uint8_t s_gen = 0;

uint32_t        s_big_hosts[BIG_HOSTS];   // FNV-1a of host:port, servers without MFL
uint8_t         s_big_next = 0;

Z2S_HttpStats   s_stats = {};

void *bigAlloc(size_t n) {
#if CONFIG_SPIRAM
  void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (p) return p;
  if (n > 16384) return nullptr;   // the gateway needs its internal RAM itself
#endif
  return malloc(n);
}

#if Z2S_HTTP_BIG
constexpr size_t PSRAM_KEEP_FREE = 256 * 1024;   // for the gateway, during a big answer

bool psramFor(size_t n) {
  return heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) >= n &&
         heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) >= n + PSRAM_KEEP_FREE;
}

uint16_t arrayMax() {
  return Z2S_LuaEngine::smallPsram() ? Z2S_HTTP_ARRAY_MAX : Z2S_HTTP_ARRAY_TOP;
}
#else
constexpr uint16_t arrayMax() { return Z2S_HTTP_ARRAY_MAX; }
#endif

void *bigRealloc(void *old, size_t n) {
#if CONFIG_SPIRAM
  // heap_caps_realloc keeps PSRAM blocks in PSRAM; a first block may come
  // from either heap, plain realloc() of a PSRAM block is fine too
  if (!old) return bigAlloc(n);
  return heap_caps_realloc(old, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
  return realloc(old, n);
#endif
}

#if CONFIG_SPIRAM
struct PsramAllocator : ArduinoJson::Allocator {
  // A big answer can become a document of megabytes, in many small blocks: on
  // a big board none of them may come from the internal RAM.
  static bool mayTake(size_t n) {
    return Z2S_LuaEngine::smallPsram() ||
           heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) >= n + PSRAM_KEEP_FREE;
  }
  void *allocate(size_t n) override { return mayTake(n) ? bigAlloc(n) : nullptr; }
  void deallocate(void *p) override { free(p); }
  // PSRAM only as well. Not refused here: ArduinoJson also shrinks blocks with
  // it and does not expect that to fail.
  void *reallocate(void *p, size_t n) override { return p ? bigRealloc(p, n) : allocate(n); }
  static Allocator *instance() { static PsramAllocator a; return &a; }
};
#define Z2S_JSON_ALLOC PsramAllocator::instance()
#else
#define Z2S_JSON_ALLOC ArduinoJson::detail::DefaultAllocator::instance()
#endif

size_t internalFree()    { return heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }
size_t internalLargest() { return heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }

void noteHeap() {
  uint32_t f = (uint32_t)internalFree();
  taskENTER_CRITICAL(&s_mux);
  if (!s_stats.heap_min_free || f < s_stats.heap_min_free) s_stats.heap_min_free = f;
  taskEXIT_CRITICAL(&s_mux);
}

// Free heap the Lua heap guard needs (lean), so a request never makes it
// stop the script.
size_t luaGuardBytes() {
#if Z2S_LUA_LEAN
  Z2S_LuaMemSettings ms{};
  Z2S_LuaEngine::instance().getMemSettings(ms);
  return (size_t)ms.guard_free_kb * 1024;
#else
  return 0;
#endif
}

uint32_t hostKey(const Url &u) {
  uint32_t h = 2166136261u;
  for (const char *p = u.host; *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
  h = (h ^ (u.port & 0xFF)) * 16777619u;
  h = (h ^ (u.port >> 8)) * 16777619u;
  return h ? h : 1;
}

bool bigHostKnown(const Url &u) {
  uint32_t k = hostKey(u);
  for (uint32_t h : s_big_hosts) if (h == k) return true;
  return false;
}

void bigHostAdd(const Url &u) {
  if (bigHostKnown(u)) return;
  s_big_hosts[s_big_next] = hostKey(u);
  s_big_next = (s_big_next + 1) % BIG_HOSTS;
}

uint8_t pendingLocked() {
  uint8_t n = s_q_count + (s_running_id ? 1 : 0);
  for (auto *r : s_results) if (r) n++;
  return n;
}

/*****************************************************************************/
// Result helpers

Z2S_HttpResult *newResult(const Req &q) {
  auto *r = static_cast<Z2S_HttpResult *>(bigAlloc(sizeof(Z2S_HttpResult)));
  if (!r) return nullptr;
  memset(r, 0, sizeof(*r));
  r->id = q.id;
#if Z2S_HTTP_BIG
  r->save_asked = q.nsave > 0;
#endif
  return r;
}

void setErr(Z2S_HttpResult *r, const char *fmt, ...) {
  if (r->err[0]) return;  // keep the first error
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(r->err, sizeof(r->err), fmt, ap);
  va_end(ap);
}

size_t jsonStrBytes(JsonVariantConst v) {
  if (!v.is<const char *>()) return 0;
  size_t n = strlen(v.as<const char *>());
  return (n < Z2S_HTTP_STR_VALUE_MAX ? n : Z2S_HTTP_STR_VALUE_MAX) + 1;
}

const char *jsonCopyStr(JsonVariantConst v, char *&strs) {
  const size_t n = jsonStrBytes(v) - 1;
  char *d = strs;
  memcpy(d, v.as<const char *>(), n);
  d[n] = '\0';
  strs += n + 1;
  return d;
}

// Marks what the request wants from the answer. false: two paths clash (a list
// and an object in the same place) or no memory.
bool buildFilter(const Req &q, JsonDocument &filter) {
  bool ok = true;
  const char *p = q.paths();
  for (uint8_t k = 0; k < q.npaths; k++) {
    ok = jsonFilterAdd(filter, p) && ok;
    p += strlen(p) + 1;
  }
#if Z2S_HTTP_BIG
  p = q.save();
  for (uint8_t k = 0; k < q.nsave; k++) {
    ok = jsonFilterAdd(filter, p) && ok;
    p += strlen(p) + 1;
    p += strlen(p) + 1;               // the key's name
  }
#endif
  return ok;
}

#if Z2S_HTTP_BIG
// Key text that is overwritten when it goes out of use
struct SecretBuf {
  char  *p = nullptr;
  size_t n = 0;
  SecretBuf() = default;
  SecretBuf(const SecretBuf &) = delete;
  SecretBuf &operator=(const SecretBuf &) = delete;
  ~SecretBuf() { Z2S_wipeFree(p, n); }
  bool alloc(size_t size) {
    p = static_cast<char *>(bigAlloc(size));
    n = p ? size : 0;
    return p;
  }
};

// Everything that storing the answer needs, ready before the request goes out
struct SaveJob {
  char      host[HOST_MAX];
  SecretBuf base;               // the keys file as it is now
  size_t    base_len = 0;
  SecretBuf work;
};

// Stores the fields of the answer. All or nothing: with one of them missing or
// no usable text, the keys stay as they are.
void saveFields(const Req &q, const char *const *found, SaveJob &job, Z2S_HttpResult *r) {
  z2s_secrets::NewValue items[z2s_secrets::SAVE_MAX];
  const char *p = q.save();
  for (uint8_t k = 0; k < q.nsave; k++) {
    const char *name = p + strlen(p) + 1;
    if (!found[k]) { setErr(r, "save: no usable text in %.48s", p); return; }
    items[k] = {name, found[k]};
    p = name + strlen(name) + 1;
  }
  const char *err = Z2S_secretsUpdate(job.host, items, q.nsave, job.base.p, job.base_len,
                                      job.work.p);
  if (err) setErr(r, "save: %s", err);
  else     r->saved = true;
}
#else
struct SaveJob;
#endif

// Fills r->vals from the JSON body. Array elements and strings are copied
// into one block after the values.
void extractJson(const Req &q, const char *src, size_t len, Z2S_HttpResult *r, SaveJob *job) {

  if (!jsonStartsLikeJson(src, len)) {
    setErr(r, "json: the response is not JSON");
    return;
  }
#if !CONFIG_SPIRAM
  // with an array index in a path the filter keeps that field of every
  // element: the document can get about as big as the response
  size_t need = luaGuardBytes() + 2 * len + 4096;
  if (internalFree() < need) {
    setErr(r, "json: low memory (free %u, need %u)", (unsigned)internalFree(), (unsigned)need);
    return;
  }
#endif

  JsonDocument filter(Z2S_JSON_ALLOC);
  buildFilter(q, filter);
  if (filter.overflowed()) { setErr(r, "json: out of memory"); return; }

  JsonDocument doc(Z2S_JSON_ALLOC);
  DeserializationError de = deserializeJson(
    doc, src, len, DeserializationOption::Filter(filter),
    DeserializationOption::NestingLimit(16));
  filter.clear();
  if (de) {
    setErr(r, "json: %s", de.c_str());
    return;
  }

  const char *p;
#if Z2S_HTTP_BIG
  // The texts to store. The script gets none of them, whatever path it asks
  // for and whatever the status is.
  const char *secret[z2s_secrets::SAVE_MAX] = {}, *usable[z2s_secrets::SAVE_MAX] = {};
  p = q.save();
  for (uint8_t k = 0; k < q.nsave; k++) {
    const JsonVariantConst v = jsonGet(doc.as<JsonVariantConst>(), p);
    if (v.is<const char *>()) {
      const JsonString s = v.as<JsonString>();
      secret[k] = s.c_str();
      if (strlen(s.c_str()) == s.size() && z2s_secrets::valueOk(s.c_str(), s.size()))
        usable[k] = s.c_str();
    }
    p += strlen(p) + 1;
    p += strlen(p) + 1;
  }
  auto hidden = [&](JsonVariantConst v) {
    for (uint8_t k = 0; k < q.nsave; k++)
      if (secret[k] && !strcmp(v.as<const char *>(), secret[k])) return true;
    return false;
  };
  if (q.nsave && job && r->status >= 200 && r->status < 300) saveFields(q, usable, *job, r);
  if (!q.npaths) return;
#else
  auto hidden = [](JsonVariantConst) { return false; };
#endif

  // pass 1: size of the strings and arrays
  const uint16_t array_max = arrayMax();
  size_t str_bytes = 0;
  size_t nitems = 0;
  p = q.paths();
  for (uint8_t k = 0; k < q.npaths; k++) {
    uint16_t n = 0;
    if (!jsonEach(doc.as<JsonVariantConst>(), p, [&](JsonVariantConst e) {
          if (n++ >= array_max) return false;
          nitems++;
          str_bytes += jsonStrBytes(e);
          return true;
        })) {
      str_bytes += jsonStrBytes(jsonGet(doc.as<JsonVariantConst>(), p));
    }
    p += strlen(p) + 1;
  }

  const size_t vals_bytes = sizeof(Z2S_HttpVal) * q.npaths;
  const size_t items_bytes = sizeof(Z2S_HttpItem) * nitems;
  auto *vals = static_cast<Z2S_HttpVal *>(bigAlloc(vals_bytes + items_bytes + str_bytes));
  if (!vals) { setErr(r, "json: out of memory"); return; }
  memset(vals, 0, vals_bytes + items_bytes);
  auto *items = reinterpret_cast<Z2S_HttpItem *>(vals + q.npaths);
  char *strs = reinterpret_cast<char *>(items + nitems);

  p = q.paths();
  for (uint8_t k = 0; k < q.npaths; k++) {
    Z2S_HttpVal &o = vals[k];
    const Z2S_HttpItem *first = items;
    const bool list = jsonEach(doc.as<JsonVariantConst>(), p, [&](JsonVariantConst e) {
      if (o.n >= array_max) return false;
      Z2S_HttpItem &t = *items++;
      o.n++;
      if (e.is<bool>())              { t.type = Z2S_HttpValType::BOOL;   t.b = e.as<bool>(); }
      else if (e.is<int32_t>())      { t.type = Z2S_HttpValType::INT;    t.i = e.as<int32_t>(); }
      else if (e.is<float>())        { t.type = Z2S_HttpValType::NUMBER; t.f = e.as<float>(); }
      else if (e.is<const char *>() && !hidden(e)) { t.type = Z2S_HttpValType::STRING; t.s = jsonCopyStr(e, strs); }
      return true;
    });
    JsonVariantConst v = jsonGet(doc.as<JsonVariantConst>(), p);
    if (list) {
      o.type = Z2S_HttpValType::ARRAY; o.items = first;
    } else if (v.is<bool>()) {
      o.type = Z2S_HttpValType::BOOL; o.b = v.as<bool>();
    } else if (v.is<int32_t>()) {
      o.type = Z2S_HttpValType::INT; o.i = v.as<int32_t>();
    } else if (v.is<double>()) {
      o.type = Z2S_HttpValType::NUMBER; o.f = v.as<double>();
    } else if (v.is<const char *>() && !hidden(v)) {
      o.type = Z2S_HttpValType::STRING; o.s = jsonCopyStr(v, strs);
    } else {
      o.type = Z2S_HttpValType::NIL;   // missing, null or an object
    }
    p += strlen(p) + 1;
  }
  r->vals = vals;
  r->nvals = q.npaths;

  auto *paths = static_cast<char *>(bigAlloc(q.paths_len));
  if (paths) {
    memcpy(paths, q.paths(), q.paths_len);
    r->paths = paths;
  } else {
    free(vals);
    r->vals = nullptr;
    r->nvals = 0;
    setErr(r, "json: out of memory");
  }
}

/*****************************************************************************/
// One HTTP exchange

struct Writer {
  Client *c;
  bool    failed = false;
  void put(const char *s, size_t n) {
    while (n && !failed) {
      size_t w = c->write(reinterpret_cast<const uint8_t *>(s), n);
      if (w == 0) { failed = true; break; }
      s += w; n -= w;
    }
  }
  void put(const char *s) { put(s, strlen(s)); }
};

// Pass-through to the TCP socket that counts raw bytes and keeps the errno
// seen when the socket went down (diagnostics for "connection closed").
class TraceClient : public Client {
 public:
  explicit TraceClient(WiFiClient &c) : _c(c) {}
  int connect(IPAddress ip, uint16_t port) override { return _c.connect(ip, port); }
  int connect(const char *h, uint16_t port) override { return _c.connect(h, port); }
  size_t write(uint8_t b) override { return write(&b, 1); }
  size_t write(const uint8_t *b, size_t n) override {
    size_t w = _c.write(b, n);
    tx += w;
    if (w < n && _c.getWriteError()) setWriteError(_c.getWriteError());
    return w;
  }
  int available() override { return _c.available(); }
  int read() override { int v = _c.read(); if (v >= 0) rx++; return v; }
  int read(uint8_t *b, size_t n) override {
    int k = _c.read(b, n);
    if (k > 0) rx += (uint32_t)k;
    return k;
  }
  int peek() override { return _c.peek(); }
  void flush() override { _c.flush(); }
  void stop() override { _c.stop(); }
  uint8_t connected() override {
    uint8_t k = _c.connected();
    if (!k && !down_errno) down_errno = errno ? errno : -1;
    return k;
  }
  operator bool() override { return (bool)_c; }
  uint32_t rx = 0, tx = 0;
  int down_errno = 0;  // 104 = reset by the server, 128 = not connected
 private:
  WiFiClient &_c;
};

// Memory for one exchange: keep the Lua guard's free heap + what the
// request needs (TLS context and the 1 KB or 16 KB record buffer).
bool memoryFor(bool tls, bool verify, bool big_tls, size_t &need_free, size_t &need_block,
               size_t &free_now, size_t &largest) {
  need_free = luaGuardBytes() + 8192;
  need_block = 2048;
  if (tls) {
    need_free += TLS_CTX_BYTES + (big_tls ? TLS_BIG_BLOCK : TLS_SMALL_BLOCK) + 4096;
    if (verify) need_free += TLS_VERIFY_BYTES;
    need_block = big_tls ? TLS_BIG_BLOCK : TLS_CTX_BYTES;
  }
  free_now = internalFree();
  largest = internalLargest();
  return free_now >= need_free && largest >= need_block;
}

enum class Outcome : uint8_t { OK, RETRY_BIG, FAILED };

// BearSSL error of a session whose handshake worked (the engine is only
// freed by stop()), alert flags included
int tlsError(BSSL_SSLClient *ssl) {
  char msg[8];
  return ssl->getLastSSLError(msg, sizeof(msg));
}

// Not hostByName(): this task runs next to loopTask, and hostByName() can crash
// the gateway while SuplaDevice looks up its server (see z2s_dns_clear.h).
bool resolveHost(const char *host, IPAddress &ip) {
  addrinfo hints = {};
  hints.ai_family   = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo *res = nullptr;
  if (lwip_getaddrinfo(host, "0", &hints, &res) != 0 || !res) return false;
  ip = IPAddress(reinterpret_cast<sockaddr_in *>(res->ai_addr)->sin_addr.s_addr);
  lwip_freeaddrinfo(res);
  return true;
}

// One request/response on one connection. RETRY_BIG: try again with a
// 16 KB TLS buffer.
// method: the request's, or GET after a redirect (then no body is sent).
// same_origin: false after a redirect to another host/port/scheme - the
// script's headers (Authorization, API keys) are not sent there.
// headers, req_body: the script's, with stored keys put in.
Outcome exchange(const Req &q, const char *headers, size_t headers_len,
                 const char *req_body, size_t req_body_len,
                 uint8_t method, bool same_origin, const Url &u,
                 uint32_t deadline_ms, bool big_tls,
                 BodyBuffer &body, ResponseParser &parser,
                 Z2S_HttpResult *r) {

  auto remaining = [&]() -> int32_t { return (int32_t)(deadline_ms - millis()); };
  const uint32_t started_ms = millis();

  // Exists only for a request that asks for the check; freed on every return
  std::unique_ptr<Z2S_TlsVerifier> verifier;
  if (q.verify) {
    if (!u.tls) { setErr(r, "verify: redirect to http:// not followed"); return Outcome::FAILED; }
    verifier.reset(new (std::nothrow) Z2S_TlsVerifier);
    if (!verifier) { setErr(r, "low memory (tls)"); return Outcome::FAILED; }
    if (!verifier->begin()) {
      setErr(r, "verify: %s", verifier->error());
      return Outcome::FAILED;
    }
  }

  size_t need_free, need_block, free_now, largest;
  if (!memoryFor(u.tls, q.verify, big_tls, need_free, need_block, free_now, largest)) {
    setErr(r, "low memory (free %u, block %u, need %u/%u)",
           (unsigned)free_now, (unsigned)largest,
           (unsigned)need_free, (unsigned)need_block);
    return Outcome::FAILED;
  }

  WiFiClient basic;
  TraceClient trace(basic);
  uint32_t hs_rx = 0, hs_tx = 0;  // raw bytes when the handshake ended
  BSSL_SSLClient *ssl = nullptr;
  Client *c = &basic;
  Outcome out = Outcome::FAILED;

  int32_t left = remaining();
  if (left <= 0) { setErr(r, "timeout"); return Outcome::FAILED; }
  IPAddress ip;
  if (!resolveHost(u.host, ip)) {
    setErr(r, "connect to %s:%u failed", u.host, (unsigned)u.port);
    return Outcome::FAILED;
  }
  left = remaining();
  if (left <= 0) { setErr(r, "timeout"); return Outcome::FAILED; }
  if (!basic.connect(ip, u.port, left > 10000 ? 10000 : left)) {
    setErr(r, "connect to %s:%u failed", u.host, (unsigned)u.port);
    return Outcome::FAILED;
  }
  noteHeap();

  if (u.tls) {
    // BSSL_SSLClient, not the ESP_SSLClient wrapper: the wrapper's
    // connectSSL(host, port) ignores host and uses the one only connect()
    // stores, so the handshake went out without SNI (or with heap garbage)
    // and servers with several sites (api.open-meteo.com) hung up after the
    // request. The wrapper's setTimeout() also takes seconds, not ms.
    ssl = new (std::nothrow) BSSL_SSLClient();
    if (!ssl) { setErr(r, "low memory (tls)"); basic.stop(); return Outcome::FAILED; }
    if (verifier) ssl->setCertStore(verifier.get());
    else ssl->setInsecure();
    ssl->setBufferSizes(big_tls ? TLS_RX_BIG : TLS_RX_SMALL, TLS_TX);
    ssl->setDebugLevel(0);
    ssl->setClient(&trace, true);
    left = remaining();
    ssl->setHandshakeTimeout(left > 0 ? (unsigned long)left : 1);
    ssl->setTimeout(left > 0 ? (unsigned long)left : 1);   // ms
    bool ok = ssl->connectSSL(u.host, u.port) != 0;  // u.host = SNI
    noteHeap();
    if (!ok) {
      ssl->stop();
      delete ssl;
      basic.stop();
      if (verifier && verifier->refused()) {
        setErr(r, "verify: %s", verifier->error());
        return Outcome::FAILED;
      }
      if (!big_tls && remaining() > 0) {
        // BearSSL can't take a record larger than its buffer: a server that
        // ignores MFL fails the handshake (certificates > 1 KB). The host is
        // remembered only if the 16 KB attempt works (runRequest).
        return Outcome::RETRY_BIG;
      }
      // A handshake that used up the whole time budget timed out (slow
      // server), it didn't fail: say so instead of "failed".
      if (remaining() <= 0)
        setErr(r, "TLS handshake with %s timed out (%u s)", u.host, (unsigned)q.timeout_s);
      else
        setErr(r, "TLS handshake with %s failed", u.host);
      return Outcome::FAILED;
    }
    if (verifier && !verifier->passed()) {   // must not happen; send nothing
      setErr(r, "verify: %s", verifier->error());
      goto done;
    }
    // (this BearSSL copy never reports a negotiated MFL: a server without
    // MFL whose certificates fit in 1 KB is caught below at the first big
    // record, BR_ERR_TOO_LARGE)
    hs_rx = trace.rx; hs_tx = trace.tx;
    c = ssl;
    r->tls = true;
    r->tls_rx = big_tls ? TLS_RX_BIG : TLS_RX_SMALL;
  }

  // Request
  {
    Writer w{c};
    char line[96];
    const bool own_body = (method == q.method);
    w.put(methodName(method));
    w.put(" ");
    if (u.path[0] == '?') w.put("/");
    w.put(u.path, pathLen(u.path));
    w.put(" HTTP/1.1\r\nHost: ");
    w.put(u.host);
    bool default_port = (u.tls && u.port == 443) || (!u.tls && u.port == 80);
    if (!default_port) { snprintf(line, sizeof(line), ":%u", (unsigned)u.port); w.put(line); }
    w.put("\r\nUser-Agent: Z2S-Gateway\r\nAccept-Encoding: identity\r\nConnection: close\r\n");
    bool send_body = own_body &&
                     (req_body_len > 0 || method == POST || method == PUT || method == PATCH);
    if (send_body) {
      snprintf(line, sizeof(line), "Content-Length: %u\r\n", (unsigned)req_body_len);
      w.put(line);
    }
    if (same_origin) w.put(headers, headers_len);
    w.put("\r\n");
    if (send_body && req_body_len) w.put(req_body, req_body_len);
    // Push the buffered request out. Not ssl->flush(): BSSL_SSLClient's
    // flush() spins until response data arrives (busy loop, blind to a
    // closed socket); available() sends pending records and returns.
    if (ssl) (void)ssl->available();
    if (w.failed) {
      setErr(r, "sending the request failed");
      goto done;
    }
  }

  // Response
  {
    uint8_t buf[512];
    while (true) {
      if (remaining() <= 0) { setErr(r, "timeout"); break; }
      int avail = c->available();
      if (avail > 0) {
        int n = c->read(buf, avail > (int)sizeof(buf) ? sizeof(buf) : (size_t)avail);
        if (n <= 0) continue;
        if (!parser.feed(buf, (size_t)n, body)) {
          setErr(r, "bad response: %s", parser.error());
          break;
        }
        if (parser.done()) { out = Outcome::OK; break; }
        if (body.oom()) { setErr(r, "low memory (body)"); break; }
      } else if (!c->connected()) {
        if (parser.finish()) { out = Outcome::OK; break; }
        int ssl_err = ssl ? tlsError(ssl) : 0;
        // Only BR_ERR_TOO_LARGE means "the 1 KB buffer was too small" (the
        // server ignored MFL and sent a bigger record): retry with 16 KB and
        // remember the host. A close without it (ssl err 0) is the server's
        // doing, and 16 KB would fail the same way: no retry.
        if (ssl && !big_tls && (ssl_err & 0xFF) == BR_ERR_TOO_LARGE) {
          bigHostAdd(u);
          if (method == GET || method == HEAD || method == PUT || method == DEL) {
            log_i("HTTP #%u: TLS record larger than 1 KB (%u B app data), retrying with 16 KB",
                  q.id, (unsigned)parser.received());
            out = Outcome::RETRY_BIG;
            break;
          }
          setErr(r, "server needs 16 KB TLS records (request not repeated, next one will work)");
          break;
        }
        if (ssl) {
          // ssl: BearSSL error (+256 = alert received, +512 = alert sent);
          // rx/tx: raw TCP bytes after the handshake; e: errno when the socket
          // went down (104 = reset by the server), 0 = TLS engine closed
          const unsigned rx = trace.rx - hs_rx, tx = trace.tx - hs_tx;
          log_w("HTTP #%u: %s, tls %u, ssl err %d, after handshake rx %u tx %u B, "
                "errno %d, app %u B, %u ms (handshake rx %u B)",
                q.id, parser.error(), (unsigned)(big_tls ? TLS_RX_BIG : TLS_RX_SMALL),
                ssl_err, rx, tx, trace.down_errno, (unsigned)parser.received(),
                (unsigned)(millis() - started_ms), (unsigned)hs_rx);
          setErr(r, "%s (tls %uK, ssl %d, rx %u tx %u, e %d)", parser.error(),
                 (unsigned)(big_tls ? TLS_RX_BIG : TLS_RX_SMALL) / 1024, ssl_err,
                 rx, tx, trace.down_errno);
        }
        else
          setErr(r, "%s", parser.error());
        break;
      } else {
        vTaskDelay(pdMS_TO_TICKS(5));
      }
    }
    noteHeap();
  }

done:
  if (ssl) { ssl->stop(); delete ssl; }
  basic.stop();
  return out;
}

// Puts the stored keys into the URL, the headers and (S3) the body of a request
// that names some. On an error r->err is set and nothing may be sent.
bool putKeysIn(const Req &q, char *url, size_t url_cap, char *headers,
               size_t headers_cap, size_t &headers_len,
#if Z2S_HTTP_BIG
               char *body, size_t body_cap, size_t &body_len, SaveJob *job,
#endif
               Z2S_HttpResult *r) {
  using namespace z2s_secrets;

  Url u;
  const char *err = nullptr;
  if (!parseUrl(q.url(), u, &err)) { setErr(r, "%s", err); return false; }

  size_t len = 0;
  char *keys = Z2S_secretsLoad(len, &err);
  if (err) { setErr(r, "key: %s", err); return false; }

  const char *bad = "";
  size_t bad_len = 0, url_len = 0;
  Expand e = expand(q.url(), q.url_len, keys, len, u.host, Enc::URL, url, url_cap,
                    url_len, bad, bad_len);
  if (e == Expand::OK)
    e = expand(q.headers(), q.headers_len, keys, len, u.host, Enc::RAW, headers,
               headers_cap, headers_len, bad, bad_len);
#if Z2S_HTTP_BIG
  bool body_long = false;
  if (e == Expand::OK && body) {
    e = expand(q.body(), q.body_len, keys, len, u.host, q.body_enc, body, body_cap,
               body_len, bad, bad_len);
    body_long = e == Expand::TOO_LONG;
  }
  // The keys for the answer: they must be there now, not only once the server
  // has given out new tokens
  if (e == Expand::OK && job) {
    strcpy(job->host, u.host);
    NewValue items[SAVE_MAX];
    const char *p = q.save();
    for (uint8_t k = 0; k < q.nsave; k++) {
      p += strlen(p) + 1;
      items[k] = {p, "x"};
      p += strlen(p) + 1;
    }
    size_t n = 0;
    e = replaceValues(keys, len, u.host, items, q.nsave, job->work.p, job->work.n, n, bad);
    bad_len = strlen(bad);
    if (e == Expand::OK) {
      memcpy(job->base.p, keys, len);
      job->base_len = len;
    }
  }
#endif
  Z2S_wipeFree(keys, len);

  switch (e) {
    case Expand::OK:         return true;
    case Expand::NO_KEY:     setErr(r, "key: %.*s is not stored", (int)bad_len, bad); break;
    case Expand::OTHER_HOST: setErr(r, "key: %.*s is for another host", (int)bad_len, bad); break;
#if Z2S_HTTP_BIG
    case Expand::TOO_LONG:
      setErr(r, "key: %s too long", body_long ? "body" : "URL or headers");
      break;
#endif
    default:                 setErr(r, "key: URL or headers too long"); break;
  }
  return false;
}

#if Z2S_HTTP_BIG
constexpr size_t KEY_BODY_MAX = Z2S_HTTP_REQ_BODY_MAX + 2048;   // with the keys in it

// What would keep the answer from being stored. Checked before the request:
// after it the old refresh token may be worth nothing.
const char *saveProblem(const Req &q) {
  JsonDocument filter(Z2S_JSON_ALLOC);
  if (!buildFilter(q, filter))
    return filter.overflowed() ? "low memory" : "the json and save paths don't fit together";
  if (!PsramAllocator::mayTake(q.max_body + 16384)) return "low memory";
  if (Z2S_LuaLib::fsFree() < SAVE_FS_FREE) return "the gateway's file system is full";
  return nullptr;
}
#endif

void runRequest(const Req &q, Z2S_HttpResult *r) {

  uint32_t start = millis();
  uint32_t deadline = start + (uint32_t)q.timeout_s * 1000;

  if (WiFi.status() != WL_CONNECTED) { setErr(r, "no Wi-Fi"); return; }

  const size_t url_cap = Z2S_HTTP_URL_MAX + (q.keys ? z2s_secrets::VALUE_MAX_LEN : 0);
  char *url = static_cast<char *>(malloc(url_cap));
  if (!url) { setErr(r, "low memory"); return; }
  strncpy(url, q.url(), Z2S_HTTP_URL_MAX - 1);
  url[Z2S_HTTP_URL_MAX - 1] = '\0';

  const char *headers = q.headers();
  size_t headers_len = q.headers_len;
  char *key_headers = nullptr;      // the headers with stored keys in them
  const char *req_body = q.body();
  size_t req_body_len = q.body_len;
  SaveJob *job = nullptr;
#if Z2S_HTTP_BIG
  SecretBuf key_body;               // the same for the body
  SaveJob save_job;
  if (q.nsave) {
    const char *why = saveProblem(q);
    if (!why && (!save_job.base.alloc(z2s_secrets::FILE_MAX) ||
                 !save_job.work.alloc(z2s_secrets::FILE_MAX))) why = "low memory";
    if (why) { setErr(r, "save: %s", why); free(url); return; }
    job = &save_job;
  }
#endif
  const size_t key_headers_cap = Z2S_HTTP_HEADERS_MAX + z2s_secrets::VALUE_MAX_LEN;
  if (q.keys) {
    key_headers = static_cast<char *>(malloc(key_headers_cap));
    bool ok = key_headers;
#if Z2S_HTTP_BIG
    if (ok && q.body_enc != z2s_secrets::Enc::RAW) ok = key_body.alloc(KEY_BODY_MAX);
#endif
    if (!ok) setErr(r, "low memory");
    if (!ok || !putKeysIn(q, url, url_cap, key_headers, key_headers_cap, headers_len,
#if Z2S_HTTP_BIG
                          key_body.p, key_body.n, req_body_len, job,
#endif
                          r)) {
      Z2S_wipeFree(key_headers, key_headers ? key_headers_cap : 0);
      Z2S_wipeFree(url, url_cap);
      return;
    }
    headers = key_headers;
#if Z2S_HTTP_BIG
    if (key_body.p) req_body = key_body.p;
#endif
  }

#if Z2S_HTTP_BIG
  const bool want_json = q.npaths > 0 || q.nsave > 0;
  const bool save = q.nsave > 0;
  const size_t cap = q.max_body, keep_max = q.keep_max;
  const bool big_body = cap > (want_json ? Z2S_HTTP_JSON_SRC_MAX : Z2S_HTTP_BODY_MAX);
#else
  const bool want_json = q.npaths > 0;
  constexpr bool save = false;
  const size_t cap = want_json ? Z2S_HTTP_JSON_SRC_MAX : Z2S_HTTP_BODY_MAX;
  constexpr size_t keep_max = Z2S_HTTP_BODY_MAX;
#endif
  uint8_t method = q.method;

  Url first;
  bool same_origin = true;
  for (uint8_t hop = 0; ; hop++) {
    Url u;
    const char *perr;
    if (!parseUrl(url, u, &perr)) { setErr(r, "%s", perr); break; }
    if (hop == 0) first = u;
    else same_origin = same_origin && u.tls == first.tls && u.port == first.port &&
                       strcasecmp(u.host, first.host) == 0;

    // the parser holds 512 B of line buffers: keep it off the 10 KB stack
    ResponseParser *parser = nullptr;
    BodyBuffer *bodyp = nullptr;
    // save: 16 KB at once. With 1 KB a bigger record would end the request after
    // the server has already replaced the token, and it can't be sent again.
    bool big = u.tls && (save || bigHostKnown(u));
    if (big && !save) {
      // The host once sent a record > 1 KB (often only for big bodies; small
      // answers fit). Without memory for 16 KB, try 1 KB rather than refuse:
      // if a big record comes, the 16 KB retry still reports low memory.
      size_t nf, nb, fr, lg;
      if (!memoryFor(true, q.verify, true, nf, nb, fr, lg) &&
          memoryFor(true, q.verify, false, nf, nb, fr, lg)) {
        log_i("HTTP #%u: no memory for 16 KB TLS (free %u, block %u), trying 1 KB",
              q.id, (unsigned)fr, (unsigned)lg);
        big = false;
      }
    }
    Outcome o = Outcome::RETRY_BIG;
    for (int attempt = 0; attempt < 2 && o == Outcome::RETRY_BIG; attempt++) {
      delete parser;
      delete bodyp;
      parser = new (std::nothrow) ResponseParser(method == HEAD);
      bodyp  = new (std::nothrow) BodyBuffer(cap, bigRealloc);
      if (!parser || !bodyp) { setErr(r, "low memory"); o = Outcome::FAILED; break; }
#if Z2S_HTTP_BIG
      // all of it before the request goes out, not halfway through the answer
      if (big_body && (!psramFor(cap + 1) || !bodyp->reserveAll())) {
        setErr(r, "low memory (max_body %u, largest free block %u)", (unsigned)cap,
               (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        o = Outcome::FAILED;
        break;
      }
      if (save && !big_body && !bodyp->reserveAll()) {
        setErr(r, "low memory");
        o = Outcome::FAILED;
        break;
      }
#endif
      o = exchange(q, headers, headers_len, req_body, req_body_len, method, same_origin, u, deadline, big || attempt > 0, *bodyp, *parser, r);
      if (attempt > 0 && o == Outcome::OK) bigHostAdd(u);
    }
    if (o == Outcome::RETRY_BIG) o = Outcome::FAILED;
    if (!parser || !bodyp) { delete parser; delete bodyp; break; }
    BodyBuffer &body = *bodyp;

    r->status = (int16_t)parser->status();
    if (o == Outcome::OK && isRedirect(parser->status()) && parser->location()[0] &&
        !save && hop < MAX_REDIRECTS && (method == GET || method == HEAD || parser->status() == 303)) {
      char *next = static_cast<char *>(malloc(Z2S_HTTP_URL_MAX));
      bool ok = next && resolveRedirect(u, parser->location(), next, Z2S_HTTP_URL_MAX);
      if (ok) {
        delete parser;
        delete bodyp;
        if (key_headers) Z2S_wipeFree(url, strlen(url)); else free(url);
        url = next;
        if (method != HEAD) method = GET;   // 303 (and old 301/302 behaviour)
        r->err[0] = '\0';
        r->tls = false;
        r->tls_rx = 0;
        continue;
      }
      free(next);
      // not followed: keep the 3xx (and its body) as the result
    }
    delete parser;

    if (o == Outcome::OK || body.size()) {
      r->body_total = (uint32_t)body.total();
#if Z2S_HTTP_BIG
      r->json_null = q.json_null;
#endif
      if (want_json && o == Outcome::OK) {
        if (body.truncated())
#if Z2S_HTTP_BIG
          setErr(r, "json: response larger than %u B%s", (unsigned)cap,
                 cap < Z2S_httpBodyTop(true) ? ", set max_body" : "");
#else
          setErr(r, "json: response larger than %u B", (unsigned)Z2S_HTTP_JSON_SRC_MAX);
#endif
        else
          extractJson(q, body.data(), body.size(), r, job);
      }
      if (save) {
        body.wipe();                  // never r.body: it has the tokens
      } else if (!want_json || q.keep_body) {
        size_t keep = body.size() < keep_max ? body.size() : keep_max;
        r->truncated = body.truncated() || keep < body.size();
        char *b = body.release();
        if (b) {
          b[keep] = '\0';   // keep <= size, the buffer has size + 1
          if (Z2S_HTTP_BIG) {         // give back what the body didn't need
            char *s2 = static_cast<char *>(bigRealloc(b, keep + 1));
            if (s2) b = s2;
          }
        }
        r->body = b;
        r->body_len = keep;
      }
    }
    delete bodyp;
    break;
  }
  if (key_headers) {
    Z2S_wipeFree(key_headers, key_headers_cap);
    Z2S_wipeFree(url, strlen(url));
  } else {
    free(url);
  }
  r->ms = millis() - start;
}

/*****************************************************************************/
// Queue / worker

Req *popReq(uint8_t &gen_out) {
  Req *q = nullptr;
  taskENTER_CRITICAL(&s_mux);
  if (s_q_count) {
    q = s_queue[s_q_head];
    s_queue[s_q_head] = nullptr;
    s_q_head = (s_q_head + 1) % Z2S_HTTP_MAX_PENDING;
    s_q_count--;
    s_running_id = q->id;
  } else {
    s_worker_running = false;
  }
  gen_out = s_gen;
  taskEXIT_CRITICAL(&s_mux);
  return q;
}

void storeResult(Z2S_HttpResult *r, uint8_t gen) {
  bool stored = false;
  taskENTER_CRITICAL(&s_mux);
  s_running_id = 0;
  if (gen == s_gen) {
    for (uint8_t k = 0; k < Z2S_HTTP_MAX_PENDING; k++) {
      if (!s_results[k]) {
        s_results[k] = r;
        s_result_ms[k] = millis();
        s_result_gen[k] = gen;
        stored = true;
        break;
      }
    }
  }
  taskEXIT_CRITICAL(&s_mux);
  if (!stored) {
    Z2S_httpFreeResult(r);
    return;
  }

  Z2S_LuaEvent ev{};
  ev.channel    = GATEWAY_EVENTS_CHANNEL_NUMBER;
  ev.watch_slot = r->id;
  ev.event_id   = Z2S_SUPLA_EVENT_ON_HTTP_DONE;
  // the Lua queue may be full for a moment (burst of Zigbee reports)
  for (int t = 0; t < 40; t++) {
    if (Z2S_LuaEngine::instance().enqueueEvent(ev)) return;
    vTaskDelay(pdMS_TO_TICKS(50));
  }
  log_w("HTTP #%u: Lua event queue full, result dropped", r->id);
  Z2S_HttpResult *mine = Z2S_httpTake(r->id);
  if (mine) Z2S_httpFreeResult(mine);
  taskENTER_CRITICAL(&s_mux);
  s_stats.dropped++;
  taskEXIT_CRITICAL(&s_mux);
}

void expireResults() {
  Z2S_HttpResult *old[Z2S_HTTP_MAX_PENDING] = {};
  uint32_t now = millis();
  taskENTER_CRITICAL(&s_mux);
  for (uint8_t k = 0; k < Z2S_HTTP_MAX_PENDING; k++) {
    if (s_results[k] && (now - s_result_ms[k] > Z2S_HTTP_RESULT_TTL_MS ||
                         s_result_gen[k] != s_gen)) {
      old[k] = s_results[k];
      s_results[k] = nullptr;
      s_stats.dropped++;
    }
  }
  taskEXIT_CRITICAL(&s_mux);
  for (auto *r : old) if (r) Z2S_httpFreeResult(r);
}

// Path without the query string: queries often carry API keys
void logLine(const Req &q, const Z2S_HttpResult *r) {
  Url u;
  const char *e;
  char path[64] = "?";
  if (parseUrl(q.url(), u, &e)) {
    size_t n = strcspn(u.path, "?#");
    if (n >= sizeof(path)) n = sizeof(path) - 1;
    memcpy(path, u.path, n);
    path[n] = '\0';
  }
  UBaseType_t hw = uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t);
  if (r->err[0])
    log_w("HTTP #%u %s %s%s -> %d, %s (%lu ms, stack min %u)", r->id,
          methodName(q.method), u.host, path, r->status, r->err,
          (unsigned long)r->ms, (unsigned)hw);
  else
    log_i("HTTP #%u %s %s%s -> %d (%lu B, %lu ms, tls %u, stack min %u)", r->id,
          methodName(q.method), u.host, path, r->status,
          (unsigned long)r->body_total, (unsigned long)r->ms,
          (unsigned)r->tls_rx, (unsigned)hw);
}

void runQueue() {
  uint8_t gen;
  while (Req *q = popReq(gen)) {
    expireResults();
    Z2S_HttpResult *r = newResult(*q);
    if (!r) {
      log_e("HTTP #%u: out of memory", q->id);
      taskENTER_CRITICAL(&s_mux);
      s_running_id = 0;
      s_stats.failed++;
      taskEXIT_CRITICAL(&s_mux);
      free(q);
      continue;
    }
    runRequest(*q, r);
    logLine(*q, r);

    uint32_t hw = uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t);
    taskENTER_CRITICAL(&s_mux);
    if (r->err[0]) s_stats.failed++; else s_stats.done++;
    if (!s_stats.stack_min_free || hw < s_stats.stack_min_free) s_stats.stack_min_free = hw;
    taskEXIT_CRITICAL(&s_mux);

    free(q);
    storeResult(r, gen);
  }
}

void worker(void *) {
#if Z2S_HTTP_BIG
  for (;;) {
    runQueue();
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
  }
#else
  runQueue();
  Z2S_endTask();   // 10 KB of internal RAM the C6 needs back
#endif
}

// s_worker_running is already set. Only the Lua task gets here.
bool startWorker() {
#if Z2S_HTTP_BIG
  if (s_worker) {
    xTaskNotifyGive(s_worker);
    return true;
  }
  return xTaskCreate(worker, "z2s_http", WORKER_STACK, nullptr, 1, &s_worker) == pdPASS;
#else
  Z2S_deleteEndedTasks();   // the 10 KB of the last one, if loop() was busy
  return xTaskCreate(worker, "z2s_http", WORKER_STACK, nullptr, 1, nullptr) == pdPASS;
#endif
}

}  // namespace

/*****************************************************************************/
// Public API

#if Z2S_HTTP_BIG
uint8_t Z2S_httpPathsTop() {
  return Z2S_LuaEngine::smallPsram() ? 16 : Z2S_HTTP_MAX_PATHS;
}

size_t Z2S_httpBodyTop(bool json) {
  if (Z2S_LuaEngine::smallPsram()) return json ? Z2S_HTTP_JSON_SRC_MAX : Z2S_HTTP_BODY_MAX;
  return json ? Z2S_HTTP_JSON_SRC_TOP : Z2S_HTTP_BODY_TOP;
}
#endif

uint8_t Z2S_httpSubmit(const Z2S_HttpSpec &s, const char **err) {

  *err = nullptr;
  size_t url_len = strlen(s.url);
  if (url_len >= Z2S_HTTP_URL_MAX) { *err = "URL too long"; return 0; }
  Url u;
  if (!parseUrl(s.url, u, err)) return 0;
#if Z2S_HTTP_BIG
  // Over http:// a {{name}} in the body stays the text it always was: nothing
  // is put in, so nothing can leak.
  const bool body_keys = u.tls && z2s_secrets::hasPlaceholder(s.body, s.body_len);
  const z2s_secrets::Enc body_enc =
      body_keys ? z2s_secrets::bodyEnc(s.headers, s.headers_len) : z2s_secrets::Enc::RAW;
  if (body_keys && body_enc == z2s_secrets::Enc::RAW) {
    *err = "a stored key in the body needs a JSON or form Content-Type";
    return 0;
  }
  if (s.nsave && !u.tls) { *err = "save needs an https:// URL"; return 0; }
  if (s.nsave > z2s_secrets::SAVE_MAX) { *err = "too many fields to save"; return 0; }
  const size_t save_len = s.save_len;
#else
  constexpr bool   body_keys = false;
  constexpr size_t save_len = 0;
#endif
  const bool keys = z2s_secrets::hasPlaceholder(s.url, url_len) ||
                    z2s_secrets::hasPlaceholder(s.headers, s.headers_len) || body_keys;
  if (keys && !u.tls) { *err = "a stored key needs an https:// URL"; return 0; }
  if (s.verify && !u.tls) { *err = "verify needs an https:// URL"; return 0; }
  if (s.headers_len > Z2S_HTTP_HEADERS_MAX) { *err = "headers too long"; return 0; }
  if (s.body_len > Z2S_HTTP_REQ_BODY_MAX) { *err = "request body too long"; return 0; }
  if (s.method >= METHOD_COUNT) { *err = "bad method"; return 0; }

  expireResults();

  size_t total = sizeof(Req) + url_len + 1 + s.headers_len + s.body_len + s.paths_len + save_len;
  auto *q = static_cast<Req *>(bigAlloc(total));
  if (!q) { *err = "out of memory"; return 0; }
  q->method      = s.method;
  q->npaths      = s.npaths;
  q->keep_body   = s.keep_body;
  q->verify      = s.verify || keys;
  q->keys        = keys;
  q->timeout_s   = s.timeout_s;
#if Z2S_HTTP_BIG
  const bool   json = s.npaths > 0;
  const size_t top  = Z2S_httpBodyTop(json), body_top = Z2S_httpBodyTop(false);
  q->max_body = !s.max_body ? (json ? Z2S_HTTP_JSON_SRC_MAX : Z2S_HTTP_BODY_MAX)
                            : s.max_body < top ? s.max_body : top;
  q->keep_max = !s.max_body ? Z2S_HTTP_BODY_MAX
                            : s.max_body < body_top ? s.max_body : body_top;
  q->json_null = s.json_null;
  q->nsave     = s.nsave;
  q->save_len  = (uint16_t)save_len;
  q->body_enc  = body_enc;
  if (s.nsave) q->keys = q->verify = true;     // the keys file is needed either way
  if (s.nsave && !json) q->max_body = Z2S_HTTP_BODY_MAX;
#endif
  q->url_len     = (uint16_t)url_len;
  q->headers_len = (uint16_t)s.headers_len;
  q->body_len    = (uint16_t)s.body_len;
  q->paths_len   = (uint16_t)s.paths_len;
  memcpy(q->data, s.url, url_len + 1);
  if (s.headers_len) memcpy((char *)q->headers(), s.headers, s.headers_len);
  if (s.body_len)    memcpy((char *)q->body(), s.body, s.body_len);
  if (s.paths_len)   memcpy((char *)q->paths(), s.paths, s.paths_len);
#if Z2S_HTTP_BIG
  if (save_len)      memcpy((char *)q->save(), s.save, save_len);
#endif

  bool queued = false, start = false;
  taskENTER_CRITICAL(&s_mux);
  if (pendingLocked() < Z2S_HTTP_MAX_PENDING) {
    // next id that is not in use
    for (int tries = 0; tries < 255; tries++) {
      uint8_t id = s_next_id;
      s_next_id = (uint8_t)(s_next_id == 255 ? 1 : s_next_id + 1);
      bool used = (id == s_running_id);
      for (uint8_t k = 0; k < s_q_count && !used; k++)
        used = s_queue[(s_q_head + k) % Z2S_HTTP_MAX_PENDING]->id == id;
      for (auto *r : s_results) if (r && r->id == id) used = true;
      if (!used) { q->id = id; break; }
    }
    q->gen = s_gen;
    s_queue[(s_q_head + s_q_count) % Z2S_HTTP_MAX_PENDING] = q;
    s_q_count++;
    queued = true;
    if (!s_worker_running) { s_worker_running = true; start = true; }
  }
  taskEXIT_CRITICAL(&s_mux);

  if (!queued) {
    free(q);
    *err = "busy";
    return 0;
  }
  uint8_t id = q->id;   // q may be freed by the worker from here on
  if (start && !startWorker()) {
    // take it back out of the queue
    taskENTER_CRITICAL(&s_mux);
    s_worker_running = false;
    Req *mine = nullptr;
    if (s_q_count) {
      uint8_t last = (s_q_head + s_q_count - 1) % Z2S_HTTP_MAX_PENDING;
      if (s_queue[last] && s_queue[last]->id == id) {
        mine = s_queue[last];
        s_queue[last] = nullptr;
        s_q_count--;
      }
    }
    taskEXIT_CRITICAL(&s_mux);
    free(mine);
    *err = "could not start the HTTP task (low memory)";
    return 0;
  }
  return id;
}

Z2S_HttpResult *Z2S_httpTake(uint8_t id) {
  Z2S_HttpResult *r = nullptr;
  taskENTER_CRITICAL(&s_mux);
  for (uint8_t k = 0; k < Z2S_HTTP_MAX_PENDING; k++) {
    if (s_results[k] && s_results[k]->id == id) {
      if (s_result_gen[k] == s_gen) r = s_results[k];
      else s_stats.dropped++;
      if (!r) {
        // old VM's result with a reused id: drop it after the lock
        Z2S_HttpResult *old = s_results[k];
        s_results[k] = nullptr;
        taskEXIT_CRITICAL(&s_mux);
        Z2S_httpFreeResult(old);
        return nullptr;
      }
      s_results[k] = nullptr;
      break;
    }
  }
  taskEXIT_CRITICAL(&s_mux);
  return r;
}

void Z2S_httpFreeResult(Z2S_HttpResult *r) {
  if (!r) return;
  free(r->body);
  free(r->vals);
  free(const_cast<char *>(r->paths));
  free(r);
}

bool Z2S_httpPending(uint8_t id) {
  bool p = false;
  taskENTER_CRITICAL(&s_mux);
  if (id == s_running_id) p = true;
  for (uint8_t k = 0; k < s_q_count && !p; k++)
    p = s_queue[(s_q_head + k) % Z2S_HTTP_MAX_PENDING]->id == id;
  for (auto *r : s_results) if (r && r->id == id) p = true;
  taskEXIT_CRITICAL(&s_mux);
  return p;
}

void Z2S_httpNewGeneration() {
  // queued requests of the old VM are dropped, a running one finishes and
  // its result is thrown away
  Req *drop[Z2S_HTTP_MAX_PENDING] = {};
  taskENTER_CRITICAL(&s_mux);
  s_gen++;
  for (uint8_t k = 0; k < s_q_count; k++) {
    uint8_t i = (s_q_head + k) % Z2S_HTTP_MAX_PENDING;
    drop[k] = s_queue[i];
    s_queue[i] = nullptr;
  }
  s_q_count = 0;
  taskEXIT_CRITICAL(&s_mux);
  for (auto *q : drop) free(q);
  expireResults();
}

void Z2S_httpGetStats(Z2S_HttpStats &out) {
  taskENTER_CRITICAL(&s_mux);
  out = s_stats;
  out.pending = pendingLocked();
  taskEXIT_CRITICAL(&s_mux);
}

#endif  // Z2S_ENABLE_LUA
