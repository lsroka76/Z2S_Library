// Host tests for examples/Z2S_Gateway/z2s_http_core.h (z2s.http core).
//
//   tools/http_host_test/run.sh        (g++ with ASan + UBSan)
//
// Needs ArduinoJson 7 (header-only): ARDUINOJSON_SRC=<path to ArduinoJson/src>

#define Z2S_HTTP_WITH_JSON 1
#include "../../examples/Z2S_Gateway/z2s_http_core.h"

#include <cstdio>
#include <random>
#include <string>
#include <vector>

using namespace z2s_http;

static int g_fail = 0, g_checks = 0;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fail++; \
  printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/*****************************************************************************/

static void testUrl() {
  Url u; const char *e;
  CHECK(parseUrl("http://192.168.1.10/status", u, &e) && !u.tls && u.port == 80 &&
        !strcmp(u.host, "192.168.1.10") && !strcmp(u.path, "/status"));
  CHECK(parseUrl("https://api.example.com", u, &e) && u.tls && u.port == 443 && !strcmp(u.path, "/"));
  CHECK(parseUrl("https://api.example.com:8443/a/b?x=1&y=2#frag", u, &e) && u.port == 8443 &&
        pathLen(u.path) == strlen("/a/b?x=1&y=2"));
  CHECK(parseUrl("http://h?x=1", u, &e) && u.path[0] == '?');
  CHECK(parseUrl("http://h#f", u, &e) && !strcmp(u.path, "/"));
  CHECK(parseUrl("http://my-host_1.local:80/", u, &e));
  CHECK(!parseUrl("ftp://x/", u, &e) && e);
  CHECK(!parseUrl("http://", u, &e));
  CHECK(!parseUrl("http://:80/", u, &e));
  CHECK(!parseUrl("http://user:pw@host/", u, &e));
  CHECK(!parseUrl("http://host:0/", u, &e));
  CHECK(!parseUrl("http://host:65536/", u, &e));
  CHECK(!parseUrl("http://host:/", u, &e));
  CHECK(!parseUrl("http://host:12a/", u, &e));
  CHECK(!parseUrl("http://ho st/", u, &e));
  CHECK(!parseUrl("http://host/a b", u, &e));
  CHECK(!parseUrl("http://host/a\r\nX: y", u, &e));
  CHECK(!parseUrl("http://[::1]/", u, &e));
  std::string longhost = "http://" + std::string(64, 'a') + "/";
  CHECK(!parseUrl(longhost.c_str(), u, &e));
  std::string okhost = "http://" + std::string(63, 'a') + "/";
  CHECK(parseUrl(okhost.c_str(), u, &e));
}

static void testHeaders() {
  CHECK(headerNameOk("Authorization", 13));
  CHECK(headerNameOk("X-Api-Key", 9));
  CHECK(!headerNameOk("Bad Name", 8));
  CHECK(!headerNameOk("", 0));
  CHECK(!headerNameOk("A:b", 3));
  CHECK(headerValueOk("Bearer abc\t123", 14));
  CHECK(!headerValueOk("a\r\nX-Evil: 1", 12));
  CHECK(!headerValueOk("a\0b", 3));
  CHECK(headerReserved("host", 4) && headerReserved("Content-Length", 14) &&
        headerReserved("TRANSFER-ENCODING", 17) && !headerReserved("Accept", 6));
  CHECK(methodFromName("get") == GET && methodFromName("DELETE") == DEL &&
        methodFromName("TRACE") == -1 && methodFromName("") == -1);
}

static void testRedirect() {
  Url u; const char *e; char out[128];
  parseUrl("https://a.com/x", u, &e);
  CHECK(resolveRedirect(u, "/y?z=1", out, sizeof(out)) && !strcmp(out, "https://a.com/y?z=1"));
  CHECK(resolveRedirect(u, "http://b.com/", out, sizeof(out)) && !strcmp(out, "http://b.com/"));
  CHECK(!resolveRedirect(u, "//evil.com/", out, sizeof(out)));
  CHECK(!resolveRedirect(u, "rel/path", out, sizeof(out)));
  CHECK(!resolveRedirect(u, "javascript:x", out, sizeof(out)));
  parseUrl("http://a.com:8080/x", u, &e);
  CHECK(resolveRedirect(u, "/q", out, sizeof(out)) && !strcmp(out, "http://a.com:8080/q"));
  char tiny[10];
  CHECK(!resolveRedirect(u, "/qqqqqqqqqqqq", tiny, sizeof(tiny)));
}

/*****************************************************************************/
// Parser

struct Res {
  bool ok = false, done = false;
  int status = 0;
  std::string body, loc, err;
};

struct StrSink : BodySink {
  std::string s;
  void body(const uint8_t *d, size_t n) override { s.append((const char *)d, n); }
};

// split: 0 = whole, 1 = byte by byte, 2 = random pieces
static Res parse(const std::string &resp, int split, bool head = false,
                 bool close_at_end = true, unsigned seed = 1) {
  ResponseParser p(head);
  StrSink sink;
  std::mt19937 rng(seed);
  size_t i = 0;
  bool ok = true;
  while (i < resp.size() && ok) {
    size_t n = split == 0 ? resp.size() : split == 1 ? 1 : 1 + rng() % 37;
    if (i + n > resp.size()) n = resp.size() - i;
    ok = p.feed((const uint8_t *)resp.data() + i, n, sink);
    i += n;
    if (p.done()) break;
  }
  Res r;
  if (ok && !p.done() && close_at_end) ok = p.finish();
  r.ok = ok && p.done();
  r.done = p.done();
  r.status = p.status();
  r.body = sink.s;
  r.loc = p.location();
  r.err = p.error();
  return r;
}

static void expectAllSplits(const std::string &resp, int status, const std::string &body,
                            bool ok = true, bool head = false) {
  for (int split = 0; split < 3; split++) {
    for (unsigned seed = 1; seed < (split == 2 ? 30u : 2u); seed++) {
      Res r = parse(resp, split, head, true, seed);
      CHECK(r.ok == ok);
      if (ok) {
        CHECK(r.status == status);
        CHECK(r.body == body);
        if (r.body != body) printf("  body [%s] want [%s] split %d\n", r.body.c_str(), body.c_str(), split);
      }
    }
  }
}

static void testParser() {
  expectAllSplits("HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello", 200, "hello");
  expectAllSplits("HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhelloEXTRA", 200, "hello");
  expectAllSplits("HTTP/1.1 200 OK\nContent-Length: 2\n\nhi", 200, "hi");   // bare LF
  expectAllSplits("HTTP/1.0 200 OK\r\n\r\nuntil close", 200, "until close");
  expectAllSplits("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n", 404, "");
  expectAllSplits("HTTP/1.1 200\r\nContent-Length: 3\r\n\r\nabc", 200, "abc");  // no reason
  expectAllSplits(
    "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n"
    "4\r\nWiki\r\n5;name=val\r\npedia\r\nE\r\n in\r\n\r\nchunks.\r\n0\r\n"
    "X-Trailer: 1\r\n\r\n", 200, "Wikipedia in\r\n\r\nchunks.");
  expectAllSplits(
    "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nContent-Length: 99\r\n\r\n"
    "3\r\nabc\r\n0\r\n\r\n", 200, "abc");   // TE wins over CL
  expectAllSplits("HTTP/1.1 200 OK\r\ntransfer-encoding: gzip, chunked\r\n\r\n1\r\nx\r\n0\r\n\r\n",
                  200, "x");
  expectAllSplits("HTTP/1.1 100 Continue\r\n\r\nHTTP/1.1 201 Created\r\nContent-Length: 2\r\n\r\nok",
                  201, "ok");
  expectAllSplits("\r\nHTTP/1.1 200 OK\r\nContent-Length: 1\r\n\r\nz", 200, "z");
  expectAllSplits("HTTP/1.1 204 No Content\r\nContent-Length: 10\r\n\r\n", 204, "");
  expectAllSplits("HTTP/1.1 304 Not Modified\r\n\r\n", 304, "");
  expectAllSplits("HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\n", 200, "", true, true);  // HEAD
  // obs-fold continuation line is ignored
  expectAllSplits("HTTP/1.1 200 OK\r\nX-A: 1\r\n  more\r\nContent-Length: 1\r\n\r\nq", 200, "q");
  // same Content-Length twice is fine
  expectAllSplits("HTTP/1.1 200 OK\r\nContent-Length: 1\r\nContent-Length: 1\r\n\r\nq", 200, "q");

  // failures
  expectAllSplits("HTTP/1.1 200 OK\r\nContent-Length: 1\r\nContent-Length: 2\r\n\r\nq", 0, "", false);
  expectAllSplits("HTTP/1.1 200 OK\r\nContent-Length: -1\r\n\r\n", 0, "", false);
  expectAllSplits("HTTP/1.1 200 OK\r\nContent-Length: 1x\r\n\r\n", 0, "", false);
  expectAllSplits("HTTP/1.1 200 OK\r\nTransfer-Encoding: gzip\r\n\r\n", 0, "", false);
  expectAllSplits("HTTP/1.0 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n", 0, "", false);
  expectAllSplits("HTTP/2 200\r\n\r\n", 0, "", false);
  expectAllSplits("SSH-2.0-OpenSSH\r\n", 0, "", false);
  expectAllSplits("HTTP/1.1 2x0 OK\r\n\r\n", 0, "", false);
  expectAllSplits("HTTP/1.1 099 OK\r\n\r\n", 0, "", false);
  expectAllSplits("HTTP/1.1 200 OK\r\nNoColonHere\r\n\r\n", 0, "", false);
  expectAllSplits("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nZZ\r\n", 0, "", false);
  expectAllSplits("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n123456789\r\n", 0, "", false);
  expectAllSplits("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabcX\r\n", 0, "", false);
  expectAllSplits("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3 x\r\nabc\r\n", 0, "", false);
  // connection closed early
  expectAllSplits("HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nabc", 0, "", false);
  expectAllSplits("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n", 0, "", false);
  expectAllSplits("HTTP/1.1 200 OK\r\nContent-Le", 0, "", false);
  expectAllSplits("", 0, "", false);

  // Location
  {
    Res r = parse("HTTP/1.1 302 Found\r\nLocation: https://x.com/y\r\nContent-Length: 0\r\n\r\n", 1);
    CHECK(r.ok && r.status == 302 && r.loc == "https://x.com/y");
    std::string longloc(300, 'a');
    r = parse("HTTP/1.1 302 Found\r\nLocation: /" + longloc + "\r\nContent-Length: 0\r\n\r\n", 2);
    CHECK(r.ok && r.loc.empty());
  }
  // long header line is cut, not an error; header block > 8 KB is
  {
    std::string big(1000, 'v');
    Res r = parse("HTTP/1.1 200 OK\r\nSet-Cookie: " + big + "\r\nContent-Length: 1\r\n\r\nk", 2);
    CHECK(r.ok && r.body == "k");
    std::string hdrs;
    for (int k = 0; k < 200; k++) hdrs += "X-H" + std::to_string(k) + ": " + std::string(50, 'z') + "\r\n";
    r = parse("HTTP/1.1 200 OK\r\n" + hdrs + "\r\n", 0);
    CHECK(!r.ok && r.err.find("too long") != std::string::npos);
    // long Content-Length value -> rejected, not silently cut
    r = parse("HTTP/1.1 200 OK\r\nContent-Length: " + std::string(300, '1') + "\r\n\r\n", 0);
    CHECK(!r.ok);
  }
  // big body through Content-Length and chunks
  {
    std::string body;
    for (int k = 0; k < 70000; k++) body += (char)('a' + k % 26);
    expectAllSplits("HTTP/1.1 200 OK\r\nContent-Length: 70000\r\n\r\n" + body, 200, body);
    std::string chunked = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n";
    for (size_t off = 0; off < body.size(); off += 4096) {
      size_t n = std::min<size_t>(4096, body.size() - off);
      char hex[16]; snprintf(hex, sizeof(hex), "%zx\r\n", n);
      chunked += hex + body.substr(off, n) + "\r\n";
    }
    chunked += "0\r\n\r\n";
    expectAllSplits(chunked, 200, body);
  }
}

/*****************************************************************************/

static int g_realloc_fail_after = -1;
static void *testRealloc(void *p, size_t n) {
  if (g_realloc_fail_after == 0) return nullptr;
  if (g_realloc_fail_after > 0) g_realloc_fail_after--;
  return realloc(p, n);
}

static void testBodyBuffer() {
  {
    BodyBuffer b(10);
    b.body((const uint8_t *)"hello", 5);
    b.body((const uint8_t *)"world!!", 7);
    CHECK(b.size() == 10 && b.truncated() && b.total() == 12 && !strcmp(b.data(), "helloworld"));
  }
  {
    BodyBuffer b(4096);
    std::string s(3000, 'x');
    for (int k = 0; k < 3; k++) b.body((const uint8_t *)s.data(), 1000);
    CHECK(b.size() == 3000 && !b.truncated() && strlen(b.data()) == 3000);
    char *raw = b.release();
    CHECK(raw && strlen(raw) == 3000);
    free(raw);
    CHECK(b.size() == 0 && !strcmp(b.data(), ""));
  }
  {
    g_realloc_fail_after = 1;    // first grow ok, second fails
    BodyBuffer b(100000, testRealloc);
    std::string s(600, 'y');
    b.body((const uint8_t *)s.data(), 400);
    b.body((const uint8_t *)s.data(), 600);
    CHECK(b.oom() && b.truncated() && b.size() == 400);
    g_realloc_fail_after = -1;
  }
  {
    BodyBuffer b(0);
    b.body((const uint8_t *)"abc", 3);
    CHECK(b.size() == 0 && b.truncated() && !strcmp(b.data(), ""));
  }
}

static void testUrlEncode() {
  char out[64];
  size_t n = urlEncode("a b&c=d/é~", strlen("a b&c=d/é~"), out, sizeof(out));
  CHECK(!strcmp(out, "a%20b%26c%3Dd%2F%C3%A9~") && n == strlen(out));
  CHECK(urlEncode("xyz", 3, nullptr, 0) == 3);
  char small[4];
  n = urlEncode("a b", 3, small, sizeof(small));
  CHECK(n == 5 && strlen(small) < sizeof(small));
}

/*****************************************************************************/
// JSON

struct CountingAllocator : ArduinoJson::Allocator {
  size_t cur = 0, peak = 0;
  void *allocate(size_t n) override {
    size_t *p = (size_t *)malloc(n + sizeof(size_t));
    if (!p) return nullptr;
    *p = n; cur += n; if (cur > peak) peak = cur;
    return p + 1;
  }
  void deallocate(void *ptr) override {
    if (!ptr) return;
    size_t *p = (size_t *)ptr - 1; cur -= *p; free(p);
  }
  void *reallocate(void *ptr, size_t n) override {
    if (!ptr) return allocate(n);
    size_t *p = (size_t *)ptr - 1; size_t old = *p;
    size_t *q = (size_t *)realloc(p, n + sizeof(size_t));
    if (!q) return nullptr;
    cur = cur - old + n; if (cur > peak) peak = cur; *q = n;
    return q + 1;
  }
};

static void extract(const char *json, std::vector<const char *> paths,
                    JsonDocument &doc, JsonDocument &filter) {
  for (auto *p : paths) CHECK(jsonFilterAdd(filter, p));
  DeserializationError e = deserializeJson(doc, json, strlen(json),
                                           DeserializationOption::Filter(filter),
                                           DeserializationOption::NestingLimit(16));
  CHECK(!e);
}

static void testJson() {
  const char *owm =
    "{\"coord\":{\"lon\":19.94,\"lat\":50.06},\"weather\":[{\"id\":800,\"main\":\"Clear\","
    "\"description\":\"clear sky\"},{\"id\":701,\"main\":\"Mist\"}],\"main\":{\"temp\":-2.5,"
    "\"feels_like\":-6.1,\"pressure\":1021,\"humidity\":86},\"wind\":{\"speed\":3.6},"
    "\"name\":\"Krakow\",\"ok\":true,\"none\":null,\"big\":12345678901}";
  JsonDocument doc, filter;
  extract(owm, {"main.temp", "main.humidity", "weather.0.main", "weather.1.main", "name",
                "ok", "none", "missing.x", "big", "coord"}, doc, filter);
  JsonVariantConst root = doc.as<JsonVariantConst>();
  CHECK(fabs(jsonGet(root, "main.temp").as<double>() + 2.5) < 1e-9);
  CHECK(jsonGet(root, "main.humidity").is<int32_t>() && jsonGet(root, "main.humidity").as<int>() == 86);
  CHECK(!strcmp(jsonGet(root, "weather.0.main").as<const char *>(), "Clear"));
  CHECK(!strcmp(jsonGet(root, "weather.1.main").as<const char *>(), "Mist"));
  CHECK(!strcmp(jsonGet(root, "name").as<const char *>(), "Krakow"));
  CHECK(jsonGet(root, "ok").is<bool>() && jsonGet(root, "ok").as<bool>());
  CHECK(jsonGet(root, "none").isNull());
  CHECK(jsonGet(root, "missing.x").isNull());
  CHECK(!jsonGet(root, "big").is<int32_t>() && jsonGet(root, "big").is<double>());
  CHECK(jsonGet(root, "coord").is<JsonObjectConst>());     // whole object kept
  CHECK(jsonGet(root, "feels_like").isNull());              // filtered out
  CHECK(doc["main"]["pressure"].isNull());                  // filtered out
  CHECK(jsonGet(root, "weather.5.main").isNull());
  CHECK(jsonGet(root, "weather.x").isNull());
  CHECK(jsonGet(root, "name.x").isNull());

  // top-level array, nested arrays, path overlap both orders
  {
    JsonDocument d, f;
    extract("[{\"t\":[1,2,3]},{\"t\":[4,5,6]}]", {"1.t.2", "0"}, d, f);
    CHECK(jsonGet(d.as<JsonVariantConst>(), "1.t.2").as<int>() == 6);
    CHECK(jsonGet(d.as<JsonVariantConst>(), "0.t.0").as<int>() == 1);
  }
  {
    JsonDocument d, f;
    extract("{\"a\":{\"b\":1,\"c\":2}}", {"a", "a.b"}, d, f);
    CHECK(jsonGet(d.as<JsonVariantConst>(), "a.c").as<int>() == 2);
  }
  {
    JsonDocument d, f;
    extract("{\"a\":{\"b\":1,\"c\":2}}", {"a.b", "a"}, d, f);
    CHECK(jsonGet(d.as<JsonVariantConst>(), "a.c").as<int>() == 2);
  }
  // numeric object keys (e.g. Shelly "0") read through the object
  {
    JsonDocument d, f;
    extract("{\"switch\":{\"0\":{\"apower\":12.5}}}", {"switch.0.apower"}, d, f);
    // filter made "switch" an array: the object key "0" is not kept
    CHECK(jsonGet(d.as<JsonVariantConst>(), "switch.0.apower").isNull());
  }
  // "*": one field of every array element
  {
    JsonDocument d, f;
    extract("{\"news\":[{\"title\":\"A\",\"n\":1,\"x\":9},{\"n\":2},null,{\"title\":\"D\",\"src\":{\"id\":\"z\"}}],\"o\":{\"title\":\"no\"}}",
            {"news.*.title", "news.*.n", "news.*.src.id", "o.*.title"}, d, f);
    JsonVariantConst r = d.as<JsonVariantConst>();
    auto list = [&](const char *p) {
      std::string s;
      bool ok = jsonEach(r, p, [&](JsonVariantConst e) {
        s += e.is<const char *>() ? e.as<const char *>() : e.is<int>() ? std::to_string(e.as<int>()) : "-";
        return true;
      });
      return ok ? s : std::string("no list");
    };
    CHECK(list("news.*.title") == "A--D");
    CHECK(list("news.*.n") == "12--");
    CHECK(list("news.*.src.id") == "---z");
    CHECK(list("news") == "----");
    CHECK(list("news.*") == "----");
    CHECK(list("o.*.title") == "no list");
    CHECK(list("gone.*.title") == "no list");
    CHECK(r["news"][0]["x"].isNull());                        // filtered out
    int n = 0;
    CHECK(jsonEach(r, "news.*.title", [&](JsonVariantConst) { return ++n < 2; }) && n == 2);
  }
  {
    JsonDocument d, f;
    extract("[{\"t\":1},{\"t\":2}]", {"*.t", "1.t"}, d, f);
    int sum = 0;
    CHECK(jsonEach(d.as<JsonVariantConst>(), "*.t", [&](JsonVariantConst e) { sum += e.as<int>(); return true; }));
    CHECK(sum == 3);
    CHECK(jsonGet(d.as<JsonVariantConst>(), "1.t").as<int>() == 2);
  }
  CHECK(jsonPathOk("a.*.b") && jsonPathOk("*") && jsonPathOk("a.b*.c*"));
  CHECK(!jsonPathOk("a.*.b.*.c"));
  // bad paths
  {
    JsonDocument f;
    CHECK(!jsonFilterAdd(f, ""));
    CHECK(!jsonFilterAdd(f, ".a"));
    CHECK(!jsonFilterAdd(f, "a."));
    CHECK(!jsonFilterAdd(f, "a..b"));
    std::string longp(200, 'a');
    CHECK(!jsonFilterAdd(f, longp.c_str()));
  }
  // invalid JSON reports an error, no crash
  {
    JsonDocument d, f;
    jsonFilterAdd(f, "a");
    CHECK(deserializeJson(d, "{\"a\":", 5, DeserializationOption::Filter(f)) != DeserializationError::Ok);
    // a filtered parse says Ok for non-JSON: jsonStartsLikeJson() catches it
    CHECK(!jsonStartsLikeJson("<html>", 6));
    CHECK(!jsonStartsLikeJson("  hello", 7));
    CHECK(!jsonStartsLikeJson("", 0));
    CHECK(jsonStartsLikeJson(" \r\n {\"a\":1}", 12));
    CHECK(jsonStartsLikeJson("\xEF\xBB\xBF[1]", 6));
    std::string deep(40, '[');
    CHECK(deserializeJson(d, deep.c_str(), deep.size(), DeserializationOption::Filter(f),
                          DeserializationOption::NestingLimit(16)) != DeserializationError::Ok);
  }
  // memory: 40 KB response, 3 values -> the document stays small
  {
    std::string big = "{\"list\":[";
    for (int k = 0; k < 400; k++) {
      if (k) big += ",";
      big += "{\"dt\":" + std::to_string(1700000000 + k * 3600) +
             ",\"main\":{\"temp\":" + std::to_string(k % 30) + ".5,\"humidity\":70},"
             "\"weather\":[{\"description\":\"light rain\"}]}";
    }
    big += "],\"city\":{\"name\":\"Krakow\"}}";
    CountingAllocator a;
    {
      JsonDocument d(&a), f(&a);
      extract(big.c_str(), {"list.3.main.temp", "city.name"}, d, f);
      CHECK(jsonGet(d.as<JsonVariantConst>(), "list.3.main.temp").as<double>() == 3.5);
      CHECK(!strcmp(jsonGet(d.as<JsonVariantConst>(), "city.name").as<const char *>(), "Krakow"));
      printf("  json: %zu B response, peak %zu B (array filter keeps every element)\n",
             big.size(), a.peak);
    }
    CHECK(a.cur == 0);
  }
}

/*****************************************************************************/
// Fuzz: random / mutated responses must never crash or overrun (ASan)

static void fuzzParser(int iters) {
  std::mt19937 rng(12345);
  const char *seeds[] = {
    "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello",
    "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n4\r\nWiki\r\n0\r\n\r\n",
    "HTTP/1.1 302 Found\r\nLocation: /x\r\n\r\n",
    "HTTP/1.1 100 Continue\r\n\r\nHTTP/1.1 200 OK\r\n\r\nbody",
  };
  size_t done = 0, failed = 0;
  for (int it = 0; it < iters; it++) {
    std::string s = seeds[rng() % 4];
    int muts = 1 + rng() % 8;
    for (int m = 0; m < muts; m++) {
      size_t pos = s.empty() ? 0 : rng() % s.size();
      switch (rng() % 5) {
        case 0: if (!s.empty()) s[pos] = (char)(rng() & 0xFF); break;
        case 1: s.insert(pos, 1, (char)(rng() & 0xFF)); break;
        case 2: if (!s.empty()) s.erase(pos, 1 + rng() % 4); break;
        case 3: s.insert(pos, std::string(rng() % 400, "\r\n:0aZ"[rng() % 6])); break;
        case 4: s.insert(pos, "\r\nContent-Length: " + std::to_string(rng() % 100000) + "\r\n"); break;
      }
    }
    BodyBuffer b(1 + rng() % 3000);
    ResponseParser p(rng() % 7 == 0);
    size_t i = 0;
    bool ok = true;
    while (i < s.size() && ok && !p.done()) {
      size_t n = 1 + rng() % 64;
      if (i + n > s.size()) n = s.size() - i;
      ok = p.feed((const uint8_t *)s.data() + i, n, b);
      i += n;
    }
    if (ok && !p.done()) p.finish();
    if (p.done()) done++; else failed++;
    // invariants
    if (b.size() > 0) CHECK(strlen(b.data()) <= b.size());
  }
  printf("  fuzz: %d inputs, %zu complete, %zu rejected/incomplete\n", iters, done, failed);
}

int main(int argc, char **argv) {
  int fuzz = argc > 1 ? atoi(argv[1]) : 200000;
  testUrl();
  testHeaders();
  testRedirect();
  testParser();
  testBodyBuffer();
  testUrlEncode();
  testJson();
  fuzzParser(fuzz);
  printf("%d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
