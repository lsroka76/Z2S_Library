// Host simulation of z2s_http.cpp: real BearSSL (ESP_SSLClient), POSIX
// sockets, threads for FreeRTOS tasks. Run by run_sim.sh.
#include <WiFi.h>
#include "z2s_http.h"
#include "z2s_http_core.h"
#include "z2s_lua_engine.h"
#include <Z2S_custom_actions_events.h>
extern "C" size_t __sanitizer_get_current_allocated_bytes(void);
#include <string>
#include <vector>

int g_log_level = 1;
size_t g_fake_free = 200000, g_fake_largest = 100000;
int g_fail_task_create = 0;
WiFiShim WiFi;
HardwareSerialShim Serial;

static int g_fail = 0, g_checks = 0;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fail++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static std::string P;   // http://127.0.0.1:PORT
static std::string S;   // https (OpenSSL, MFL)
static std::string G;   // https (Go, no MFL)
static std::string E;   // https (OpenSSL, EC cert)

static Z2S_HttpSpec spec(const std::string &url) {
  Z2S_HttpSpec s{};
  static std::string keep[64]; static int k = 0;
  keep[k % 64] = url; s.url = keep[k++ % 64].c_str();
  s.timeout_s = 10;
  return s;
}

// waits for the event of id and takes the result
static Z2S_HttpResult *waitResult(uint8_t id, uint32_t max_ms = 40000) {
  uint32_t t0 = millis();
  while (millis() - t0 < max_ms) {
    Z2S_LuaEvent ev;
    while (Z2S_LuaEngine::instance().takeEvent(ev)) {
      if (ev.event_id != Z2S_SUPLA_EVENT_ON_HTTP_DONE || ev.channel != 0xFE) { printf("bad event\n"); continue; }
      Z2S_HttpResult *r = Z2S_httpTake(ev.watch_slot);
      if (ev.watch_slot == id) return r;
      Z2S_httpFreeResult(r);
    }
    delay(5);
  }
  return nullptr;
}

static Z2S_HttpResult *run(Z2S_HttpSpec s) {
  const char *err = nullptr;
  uint8_t id = Z2S_httpSubmit(s, &err);
  if (!id) { printf("  submit failed: %s\n", err); return nullptr; }
  return waitResult(id);
}

static const Z2S_HttpVal *val(Z2S_HttpResult *r, const char *path) {
  const char *p = r->paths;
  for (uint8_t k = 0; k < r->nvals; k++) {
    if (!strcmp(p, path)) return &r->vals[k];
    p += strlen(p) + 1;
  }
  return nullptr;
}

static Z2S_HttpSpec jsonSpec(const std::string &url, std::vector<const char *> paths) {
  Z2S_HttpSpec s = spec(url);
  static std::string blob[16]; static int k = 0;
  std::string &b = blob[k++ % 16]; b.clear();
  for (auto *p : paths) { b += p; b.push_back('\0'); }
  s.paths = b.data(); s.paths_len = b.size(); s.npaths = (uint8_t)paths.size();
  return s;
}

static void basic(const std::string &base, const char *name) {
  printf("-- %s\n", name);
  Z2S_HttpResult *r;

  r = run(spec(base + "/json"));
  CHECK(r && r->status == 200 && !r->err[0] && r->body && strstr(r->body, "\"humidity\": 86"));
  if (r) printf("  /json %d %ums tls_rx %u err '%s'\n", r->status, r->ms, r->tls_rx, r->err);
  Z2S_httpFreeResult(r);

  r = run(jsonSpec(base + "/json", {"main.temp", "main.humidity", "weather.0.main", "name", "ok", "none", "nope.x"}));
  CHECK(r && r->status == 200 && !r->err[0] && !r->body && r->nvals == 7);
  if (r && r->nvals == 7) {
    CHECK(val(r, "main.temp")->type == Z2S_HttpValType::NUMBER && val(r, "main.temp")->f == -2.5);
    CHECK(val(r, "main.humidity")->type == Z2S_HttpValType::INT && val(r, "main.humidity")->i == 86);
    CHECK(val(r, "weather.0.main")->type == Z2S_HttpValType::STRING && !strcmp(val(r, "weather.0.main")->s, "Clear"));
    CHECK(!strcmp(val(r, "name")->s, "Krak\xC3\xB3w"));
    CHECK(val(r, "ok")->type == Z2S_HttpValType::BOOL && val(r, "ok")->b);
    CHECK(val(r, "none")->type == Z2S_HttpValType::NIL);
    CHECK(val(r, "nope.x")->type == Z2S_HttpValType::NIL);
  }
  Z2S_httpFreeResult(r);

  {
    Z2S_HttpSpec s = jsonSpec(base + "/json", {"main.temp"});
    s.keep_body = true;
    r = run(s);
    CHECK(r && r->body && r->nvals == 1 && val(r, "main.temp")->f == -2.5);
    Z2S_httpFreeResult(r);
  }

  r = run(jsonSpec(base + "/chunked", {"main.pressure"}));
  CHECK(r && r->status == 200 && !r->err[0] && val(r, "main.pressure")->i == 1021);
  Z2S_httpFreeResult(r);

  r = run(jsonSpec(base + "/forecast", {"list.59.main.temp", "city.name"}));
  CHECK(r && !r->err[0] && val(r, "list.59.main.temp")->f == 59.5 && !strcmp(val(r, "city.name")->s, "Krakow"));
  if (r && r->err[0]) printf("  forecast err %s\n", r->err);
  Z2S_httpFreeResult(r);

  r = run(spec(base + "/chunked-big"));
  CHECK(r && r->status == 200 && r->truncated && r->body_len == Z2S_HTTP_BODY_MAX && r->body_total == 100100);
  Z2S_httpFreeResult(r);

  r = run(spec(base + "/big"));
  CHECK(r && r->status == 200 && r->truncated && r->body_len == Z2S_HTTP_BODY_MAX && r->body_total == 100100 && !r->err[0]);
  Z2S_httpFreeResult(r);

  r = run(jsonSpec(base + "/big", {"a"}));
  CHECK(r && r->err[0] && strstr(r->err, "larger than"));
  Z2S_httpFreeResult(r);

  r = run(jsonSpec(base + "/html", {"a"}));
  CHECK(r && r->status == 200 && strstr(r->err, "not JSON"));
  Z2S_httpFreeResult(r);

  r = run(spec(base + "/redirect"));
  CHECK(r && r->status == 200 && r->body && strstr(r->body, "Clear"));
  Z2S_httpFreeResult(r);

  r = run(spec(base + "/loop"));
  CHECK(r && r->status == 302 && !r->err[0]);
  Z2S_httpFreeResult(r);

  {
    Z2S_HttpSpec s = spec(base + "/echo?a=1");
    s.method = z2s_http::POST;
    const char *h = "Content-Type: application/json\r\nAuthorization: Bearer xyz\r\nX-Num: 42\r\n";
    s.headers = h; s.headers_len = strlen(h);
    s.body = "{\"v\":1}"; s.body_len = 7;
    r = run(s);
    CHECK(r && r->status == 200 && r->body && strstr(r->body, "\"method\": \"POST\"") &&
          strstr(r->body, "{\\\"v\\\":1}") && strstr(r->body, "Bearer xyz") &&
          strstr(r->body, "\"xnum\": \"42\"") && strstr(r->body, "Z2S-Gateway") &&
          strstr(r->body, "/echo?a=1"));
    if (r && r->body) printf("  echo: %.200s\n", r->body);
    Z2S_httpFreeResult(r);
  }
  {
    Z2S_HttpSpec s = spec(base + "/see-other");
    s.method = z2s_http::POST; s.body = "x=1"; s.body_len = 3;
    r = run(s);
    if (r) printf("  303: %d '%s' %.120s\n", r->status, r->err, r->body ? r->body : "-");
    CHECK(r && r->status == 200 && r->body && strstr(r->body, "\"method\": \"GET\""));
    Z2S_httpFreeResult(r);
  }
  {
    // redirect to another origin (127.0.0.1 vs localhost): no Authorization there
    std::string other = base.find("localhost") != std::string::npos ? P : S;
    std::string target = other + "/echo";
    Z2S_HttpSpec s = spec(base + "/redirect-to?" + target);
    const char *h = "Authorization: Bearer secret\r\n";
    s.headers = h; s.headers_len = strlen(h);
    r = run(s);
    CHECK(r && r->status == 200 && r->body && strstr(r->body, "\"auth\": null"));
    if (r) printf("  cross-origin: %d %.80s\n", r->status, r->body ? r->body : r->err);
    Z2S_httpFreeResult(r);
    s = spec(base + "/redirect-to?" + base + "/echo");
    s.headers = h; s.headers_len = strlen(h);
    r = run(s);
    CHECK(r && r->status == 200 && r->body && strstr(r->body, "Bearer secret"));
    Z2S_httpFreeResult(r);
  }
  {
    Z2S_HttpSpec s = spec(base + "/echo");
    s.method = z2s_http::PUT;   // PUT with no body sends Content-Length: 0
    r = run(s);
    CHECK(r && r->status == 200 && strstr(r->body, "\"method\": \"PUT\""));
    Z2S_httpFreeResult(r);
  }
  {
    Z2S_HttpSpec s = spec(base + "/json");
    s.method = z2s_http::HEAD;
    r = run(s);
    CHECK(r && r->status == 200 && r->body_len == 0 && !r->err[0]);
    Z2S_httpFreeResult(r);
  }
  r = run(spec(base + "/status?503"));
  CHECK(r && r->status == 503 && !r->err[0] && strstr(r->body, "503"));
  Z2S_httpFreeResult(r);
  r = run(spec(base + "/nothing-here"));
  CHECK(r && r->status == 404);
  Z2S_httpFreeResult(r);
  r = run(spec(base + "/empty"));
  CHECK(r && r->status == 200 && r->body_len == 0 && !r->err[0]);
  Z2S_httpFreeResult(r);
  r = run(spec(base + "/badcl"));
  CHECK(r && r->status == 200 && strstr(r->err, "closed before the end"));
  Z2S_httpFreeResult(r);
  r = run(spec(base + "/trickle"));
  CHECK(r && r->status == 200 && r->body_len == 20 && !r->err[0]);
  Z2S_httpFreeResult(r);
  {
    Z2S_HttpSpec s = spec(base + "/slow?4");
    s.timeout_s = 2;
    uint32_t t0 = millis();
    r = run(s);
    uint32_t dt = millis() - t0;
    CHECK(r && !strcmp(r->err, "timeout") && dt < 3000);
    Z2S_httpFreeResult(r);
  }
}

static size_t heapInUse() { return __sanitizer_get_current_allocated_bytes(); }

int main(int argc, char **argv) {
  P = std::string("http://127.0.0.1:") + argv[1];
  S = std::string("https://localhost:") + argv[2];
  G = std::string("https://localhost:") + argv[3];
  E = std::string("https://localhost:") + argv[4];
  int soak = argc > 5 ? atoi(argv[5]) : 100;

  printf("-- TLS buffer sizes (MFL fallback)\n");
  {
    Z2S_HttpResult *r = run(spec(S + "/json"));
    CHECK(r && r->tls && r->tls_rx == 1024 && r->status == 200);
    Z2S_httpFreeResult(r);
    r = run(spec(S + "/big"));
    CHECK(r && r->tls_rx == 1024 && r->status == 200 && r->body_total == 100100);
    Z2S_httpFreeResult(r);
    r = run(spec(G + "/json"));     // small cert, small answer: 1 KB is enough
    CHECK(r && r->tls && r->tls_rx == 1024 && r->status == 200);
    Z2S_httpFreeResult(r);
    r = run(spec(G + "/big"));      // 16 KB record -> TOO_LARGE -> retried with 16 KB
    CHECK(r && r->tls_rx == 16384 && r->status == 200 && r->body_total == 100100 && !r->err[0]);
    if (r) printf("  Go /big: %d rx %u err '%s' %u ms\n", r->status, r->tls_rx, r->err, r->ms);
    Z2S_httpFreeResult(r);
    r = run(spec(G + "/json"));     // remembered
    CHECK(r && r->tls_rx == 16384);
    Z2S_httpFreeResult(r);
    r = run(spec(S + "/json"));     // other port of the same host stays small
    CHECK(r && r->tls_rx == 1024);
    Z2S_httpFreeResult(r);
  }

  basic(P, "plain HTTP");
  basic(S, "HTTPS OpenSSL RSA (MFL)");
  basic(E, "HTTPS OpenSSL EC (MFL)");
  basic(G, "HTTPS Go (no MFL -> 16 KB)");

  printf("-- errors\n");
  {
    Z2S_HttpResult *r = run(spec("http://127.0.0.1:1/x"));
    CHECK(r && r->status == 0 && strstr(r->err, "connect"));
    Z2S_httpFreeResult(r);
    r = run(spec("http://no-such-host.invalid/x"));
    CHECK(r && r->status == 0 && strstr(r->err, "connect"));
    Z2S_httpFreeResult(r);
    {  // ChaCha20-Poly1305 suite (open-meteo picks it), small and big bodies
      const char *paths[] = {"/notify", "/json", "/forecast", "/chunked-big"};
      for (const char *v : paths) {
        Z2S_HttpResult *rr = run(spec(std::string("https://localhost:18447") + v));
        CHECK(rr && rr->status == 200 && !rr->err[0]);
        if (rr && rr->err[0]) printf("  chacha %s: %s\n", v, rr->err);
        Z2S_httpFreeResult(rr);
      }
    }
    {  // response + close_notify (+ FIN or RST) in one burst, like open-meteo
      const char *variants[] = {"/notify", "/notify?rst"};
      for (const char *v : variants) {
        Z2S_HttpResult *rr = run(jsonSpec(S + v, {"main.temp"}));
        CHECK(rr && rr->status == 200 && !rr->err[0] && rr->nvals == 1);
        if (rr && rr->err[0]) printf("  %s: %s\n", v, rr->err);
        Z2S_httpFreeResult(rr);
      }
    }
    {  // server resets TCP after reading the request: clean error with diagnostics
      Z2S_HttpResult *rr = run(spec("https://localhost:18446/json"));
      CHECK(rr && rr->status == 0 && strstr(rr->err, "closed before the response headers"));
      CHECK(rr && strstr(rr->err, "tls 1K") && strstr(rr->err, "e 104"));  // no 16 KB retry
      if (rr) printf("  rst: %s\n", rr->err);
      Z2S_httpFreeResult(rr);
    }
    r = run(spec(std::string("https://127.0.0.1:") + argv[1] + "/json"));   // TLS to a plain port
    CHECK(r && r->status == 0 && strstr(r->err, "TLS"));
    if (r) printf("  tls->plain: %s (%u ms)\n", r->err, r->ms);
    Z2S_httpFreeResult(r);
    r = run(spec(std::string("http://localhost:") + argv[2] + "/json"));     // plain to TLS port
    CHECK(r && r->status == 0 && r->err[0]);
    if (r) printf("  plain->tls: %s\n", r->err);
    Z2S_httpFreeResult(r);
    r = run(spec(P + "/garbage"));
    CHECK(r && r->status == 0 && strstr(r->err, "bad response"));
    Z2S_httpFreeResult(r);

    WiFi.s = 0;
    r = run(spec(P + "/json"));
    CHECK(r && !strcmp(r->err, "no Wi-Fi"));
    Z2S_httpFreeResult(r);
    WiFi.s = WL_CONNECTED;

    g_fake_free = 30000;   // guard 24 KB + request
    r = run(spec(P + "/json"));
    CHECK(r && strstr(r->err, "low memory"));
    Z2S_httpFreeResult(r);
    g_fake_free = 60000; g_fake_largest = 10000;   // enough for 1 KB TLS, not for 16 KB
    r = run(spec(S + "/json"));
    CHECK(r && r->status == 200);
    if (r && r->status != 200) printf("  S small with 10K block: %s\n", r->err);
    Z2S_httpFreeResult(r);
    r = run(spec(G + "/json"));   // host remembered as 16 KB, no block for it: tries 1 KB
    CHECK(r && r->status == 200 && r->tls_rx == 1024 && !r->err[0]);
    if (r && r->err[0]) printf("  remembered host, no 16 KB block: %s\n", r->err);
    Z2S_httpFreeResult(r);
    r = run(spec(G + "/big"));    // ...but a big record still needs 16 KB
    CHECK(r && strstr(r->err, "low memory"));
    if (r) printf("  no block for 16 KB: %s\n", r->err);
    Z2S_httpFreeResult(r);
    g_fake_free = 200000; g_fake_largest = 100000;

    const char *err;
    Z2S_HttpSpec s = spec("ftp://x/");
    CHECK(Z2S_httpSubmit(s, &err) == 0 && err);
    std::string longurl = P + "/" + std::string(400, 'a');
    s = spec(longurl);
    CHECK(Z2S_httpSubmit(s, &err) == 0 && !strcmp(err, "URL too long"));
    s = spec(P + "/echo"); s.body_len = Z2S_HTTP_REQ_BODY_MAX + 1; s.body = "x";
    CHECK(Z2S_httpSubmit(s, &err) == 0);

    g_fail_task_create = 1;
    s = spec(P + "/json");
    CHECK(Z2S_httpSubmit(s, &err) == 0 && strstr(err, "task"));
    g_fail_task_create = 0;
    Z2S_HttpStats st; Z2S_httpGetStats(st);
    CHECK(st.pending == 0);
  }

  printf("-- queue limit, busy, ordering\n");
  {
    const char *err;
    uint8_t ids[5];
    for (int k = 0; k < 4; k++) { Z2S_HttpSpec s = spec(P + "/slow?0.3"); ids[k] = Z2S_httpSubmit(s, &err); CHECK(ids[k]); }
    Z2S_HttpSpec s = spec(P + "/json");
    ids[4] = Z2S_httpSubmit(s, &err);
    CHECK(ids[4] == 0 && !strcmp(err, "busy"));
    for (int k = 0; k < 4; k++) { CHECK(Z2S_httpPending(ids[k])); }
    for (int k = 0; k < 4; k++) {
      Z2S_HttpResult *r = waitResult(ids[k]);
      CHECK(r && r->status == 200);
      Z2S_httpFreeResult(r);
    }
    for (int k = 0; k < 4; k++) CHECK(!Z2S_httpPending(ids[k]));
  }

  printf("-- Lua event queue full -> result dropped, no leak\n");
  {
    const char *err;
    Z2S_LuaEngine::instance().refuse = true;
    Z2S_HttpSpec s = spec(P + "/json");
    uint8_t id = Z2S_httpSubmit(s, &err);
    CHECK(id);
    uint32_t t0 = millis();
    while (Z2S_httpPending(id) && millis() - t0 < 10000) delay(20);
    CHECK(!Z2S_httpPending(id));
    Z2S_LuaEngine::instance().refuse = false;
    Z2S_HttpStats st; Z2S_httpGetStats(st);
    CHECK(st.dropped >= 1);
  }

  printf("-- VM reload while requests run\n");
  {
    const char *err;
    Z2S_HttpSpec s = spec(P + "/slow?0.5");
    uint8_t a = Z2S_httpSubmit(s, &err);
    uint8_t b = Z2S_httpSubmit(s, &err);
    delay(100);
    Z2S_httpNewGeneration();
    CHECK(!Z2S_httpPending(b));         // queued one dropped
    delay(1500);
    Z2S_LuaEvent ev; bool got = false;
    while (Z2S_LuaEngine::instance().takeEvent(ev)) got = true;
    CHECK(!got);                        // running one finished silently
    CHECK(!Z2S_httpPending(a));
    Z2S_HttpResult *r = run(spec(P + "/json"));
    CHECK(r && r->status == 200);
    Z2S_httpFreeResult(r);
  }

  printf("-- undelivered result expires\n");
  {
    // not taken: stays pending until TTL; we only check it is pending now
    const char *err;
    Z2S_HttpSpec s = spec(P + "/json");
    uint8_t id = Z2S_httpSubmit(s, &err);
    delay(500);
    Z2S_LuaEvent ev; while (Z2S_LuaEngine::instance().takeEvent(ev)) {}
    CHECK(Z2S_httpPending(id));
    Z2S_HttpResult *r = Z2S_httpTake(id);
    CHECK(r != nullptr);
    Z2S_httpFreeResult(r);
  }

  printf("-- soak: %d rounds mixed requests (heap must stay flat)\n", soak);
  {
    size_t h0 = 0;
    const std::string urls[] = {P + "/json", S + "/chunked", G + "/json", E + "/forecast",
                                P + "/redirect", S + "/big", P + "/status?500", G + "/chunked"};
    int ok = 0, fail = 0;
    for (int round = 0; round < soak; round++) {
      for (int k = 0; k < 8; k++) {
        Z2S_HttpSpec s = (k % 2) ? jsonSpec(urls[k], {"main.temp", "list.1.dt"}) : spec(urls[k]);
        Z2S_HttpResult *r = run(s);
        if (r && (r->status == 200 || r->status == 500)) ok++; else { fail++; if (r) printf("  soak err %s %s\n", urls[k].c_str(), r->err); }
        Z2S_httpFreeResult(r);
      }
      if (round == 2) h0 = heapInUse();
      if (round == soak - 1) {
        size_t h1 = heapInUse();
        printf("  heap in use after round 3: %zu, after round %d: %zu (diff %ld)\n",
               h0, soak, h1, (long)h1 - (long)h0);
        CHECK((long)h1 - (long)h0 < 4096);
      }
    }
    printf("  %d ok, %d failed\n", ok, fail);
    CHECK(fail == 0);
    Z2S_HttpStats st; Z2S_httpGetStats(st);
    printf("  stats: done %u failed %u dropped %u pending %u\n", st.done, st.failed, st.dropped, st.pending);
  }

  delay(300);
  printf("%d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
