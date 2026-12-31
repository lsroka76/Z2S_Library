// Host test of the certificate check for online updates. Run by run.sh.
//
// Real code: fetchLatestGatewayTag() and GitHubClient, cut out of
// z2s_version_info.cpp, z2s_tls_verify.cpp, BearSSL (ESP_SSLClient), the
// Arduino core's NetworkClientSecure, ESP-IDF's esp_crt_bundle.c, mbedTLS.
// Not real: the servers (local) and the roots (a private CA, written by
// tools/gen_tls_roots.py).
#include <map>
#include <string>
#include <malloc.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <Z2S_ssl_client.h>
#include <esp_heap_caps.h>
#include <esp_crt_bundle.h>
#define ESP_OK 0
#include "z2s_tls_verify.h"
#include "z2s_clock.h"
#undef vTaskDelay
#define vTaskDelay(t) delay(t)
#define pdMS_TO_TICKS(x) (x)

int g_log_level = 0;
size_t g_fake_free = 200000, g_fake_largest = 100000;
WiFiShim WiFi;
HardwareSerialShim Serial;
NetworkShim Network;
extern "C" { extern const uint8_t no_bundle_start[] asm("_binary_x509_crt_bundle_start"); extern const uint8_t no_bundle_end[] asm("_binary_x509_crt_bundle_end");
const uint8_t no_bundle_start[4] = {}; const uint8_t no_bundle_end[1] = {}; }

static std::map<std::string, int> g_route;
int testPort(const char *host) { auto i = g_route.find(host); return i == g_route.end() ? 0 : i->second; }

extern "C" int __real_getaddrinfo(const char *, const char *, const addrinfo *, addrinfo **);
extern "C" int __wrap_getaddrinfo(const char *host, const char *, const addrinfo *h, addrinfo **r) {
  const int port = testPort(host);
  return port ? __real_getaddrinfo("127.0.0.1", std::to_string(port).c_str(), h, r) : EAI_NONAME;
}

static constexpr const char GITHUB_HOST[] = "github.com";
static constexpr const char GITHUB_LATEST_PATH[] = "/lsroka76/Z2S_Library/releases/latest";
#include "cut.inc"

static int g_fail = 0, g_checks = 0;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fail++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

// Peak heap while f runs, over what was there before
static size_t g_now, g_peak;
extern "C" void *__real_malloc(size_t); extern "C" void __real_free(void *);
extern "C" void *__real_calloc(size_t, size_t); extern "C" void *__real_realloc(void *, size_t);
static void *add(void *p) { if (p) { g_now += malloc_usable_size(p); if (g_now > g_peak) g_peak = g_now; } return p; }
extern "C" void *__wrap_malloc(size_t n) { return add(__real_malloc(n)); }
extern "C" void *__wrap_calloc(size_t a, size_t b) { return add(__real_calloc(a, b)); }
extern "C" void __wrap_free(void *p) { if (p) g_now -= malloc_usable_size(p); __real_free(p); }
extern "C" void *__wrap_realloc(void *p, size_t n) { if (p) g_now -= malloc_usable_size(p); return add(__real_realloc(p, n)); }
void *operator new(size_t n) { return __wrap_malloc(n); }
void *operator new(size_t n, const std::nothrow_t &) noexcept { return __wrap_malloc(n); }
void *operator new[](size_t n) { return __wrap_malloc(n); }
void *operator new[](size_t n, const std::nothrow_t &) noexcept { return __wrap_malloc(n); }
void operator delete(void *p) noexcept { __wrap_free(p); }
void operator delete(void *p, size_t) noexcept { __wrap_free(p); }
void operator delete[](void *p) noexcept { __wrap_free(p); }
void operator delete[](void *p, size_t) noexcept { __wrap_free(p); }

enum { GH = 19441, CDN, UNKNOWN, OTHER, SELF, EXPIRED, FULL };

static void check(const char *what, int port, const char *want) {
  g_route["github.com"] = port;
  char tag[24] = {}, err[80] = {};
  g_now = g_peak = 0;
  const bool ok = fetchLatestGatewayTag(tag, sizeof(tag), err, sizeof(err));
  printf("  version check  %-30s %s\n", what, ok ? tag : err);
  if (want) CHECK(!ok && !tag[0] && strstr(err, want) && strlen(err) < sizeof(err) - 1);
  else      CHECK(ok && !strcmp(tag, "v9.8.7"));
}

static bool request(WiFiClientSecure &c, const char *host, size_t want) {
  if (!c.connect(host, 443, 5000)) return false;
  c.printf("GET /file HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n\r\n", host);
  size_t got = 0; uint8_t b[1024];
  for (uint32_t t = millis(); millis() - t < 5000 && got < want;) {
    int n = c.read(b, sizeof(b));
    if (n > 0) got += n; else if (!c.connected()) break; else delay(1);
  }
  return got >= want;
}

// github.com, then the file host, with one client like httpUpdate does
static void install(const char *what, int gh, int cdn, bool ok1, bool ok2) {
  g_route["github.com"] = gh;
  g_route["release-assets.githubusercontent.com"] = cdn;
  GitHubClient c;
  const bool r1 = request(c, "github.com", 10);
  const bool ref1 = c.refused();
  c.stop();
  bool r2 = false;
  if (r1) r2 = request(c, "release-assets.githubusercontent.com", 100000);
  printf("  download       %-30s github.com %s, file host %s\n", what,
         r1 ? "ok" : ref1 ? "REFUSED" : "failed",
         !r1 ? "not asked" : r2 ? "ok" : c.refused() ? "REFUSED" : "failed");
  CHECK(r1 == ok1 && ref1 == !ok1);
  if (r1) CHECK(r2 == ok2 && c.refused() == !ok2);
}

int main() {
  printf("-- GitHub as it is (Let's Encrypt, 3 certificates)\n");
  check("known CA", GH, nullptr);
  install("known CA", GH, CDN, true, true);
  check("known CA, 4 certificates", FULL, nullptr);
  install("known CA, 4 certificates", FULL, CDN, true, true);

  printf("-- case 1: GitHub moves to an unknown CA\n");
  check("unknown CA", UNKNOWN, "not from a trusted CA");
  install("unknown CA on github.com", UNKNOWN, CDN, false, false);
  install("unknown CA on the file host", GH, UNKNOWN, true, false);

  printf("-- someone else's server\n");
  check("known CA, other host name", OTHER, "another host name");
  install("known CA, other host name", OTHER, CDN, false, false);
  check("self-signed", SELF, "not from a trusted CA");
  install("self-signed", GH, SELF, true, false);
  g_route.erase("github.com");
  { GitHubClient c; CHECK(!c.connect("github.com", 443, 1000) && !c.refused()); }
  g_route["github.com"] = 1;   // nobody listens
  { GitHubClient c; CHECK(!c.connect("github.com", 443, 1000) && !c.refused()); }
  { char t[24], e[80] = {}; CHECK(!fetchLatestGatewayTag(t, 24, e, 80) && !strcmp(e, "GitHub connection failed")); }

  printf("-- case 2: the gateway's time\n");
  Z2S_Clock::unset = true;
  check("no time yet", GH, "clock is not set");
  Z2S_Clock::unset = false;
  Z2S_Clock::offset = -20 * 86400;
  check("20 days behind", GH, "not valid yet");
  Z2S_Clock::offset = 3650L * 86400;
  check("10 years ahead", GH, "expired");
  Z2S_Clock::offset = 3600;
  check("one hour ahead", GH, nullptr);
  Z2S_Clock::offset = 0;
  check("server certificate expired", EXPIRED, "expired");
  install("server certificate expired", EXPIRED, CDN, true, true);   // dates are not checked here

  printf("-- why GitHubClient does not use setCACertBundle()\n");
  {
    g_route["github.com"] = GH;
    g_route["release-assets.githubusercontent.com"] = CDN;
    WiFiClientSecure c;
    size_t len; const uint8_t *b = Z2S_tlsRootBundle(len);
    c.setCACertBundle(b, len);
    const bool r1 = request(c, "github.com", 10);
    c.stop();
    const bool r2 = c.connect("release-assets.githubusercontent.com", 443, 5000);
    printf("  plain setCACertBundle(): first host %s, second host %s\n", r1 ? "ok" : "fails", r2 ? "ok" : "fails");
    CHECK(r1);
  }

  printf("-- heap at the peak of a connection (64-bit host, so only the difference counts)\n");
  g_route["github.com"] = FULL;
  long peak[2];
  for (int k = 0; k < 2; k++) {
    g_now = g_peak = 0;
    if (k) { GitHubClient c; CHECK(request(c, "github.com", 10)); }
    else   { WiFiClientSecure c; c.setInsecure(); CHECK(request(c, "github.com", 10)); }
    peak[k] = g_peak;
  }
  printf("  mbedTLS: unchecked %ld B, checked %ld B, difference %ld B\n", peak[0], peak[1], peak[1] - peak[0]);
  for (int k = 0; k < 2; k++) {
    g_now = g_peak = 0;
    WiFiClient t; ESP_SSLClient c; Z2S_TlsVerifier v;
    if (k) { CHECK(v.begin(false)); c.setCertStore(&v); } else c.setInsecure();
    c.setBufferSizes(16384, 512); c.setClient(&t);
    CHECK(c.connect("github.com", 443));
    c.stop();
    peak[k] = g_peak;
  }
  printf("  BearSSL: unchecked %ld B, checked %ld B, difference %ld B\n", peak[0], peak[1], peak[1] - peak[0]);

  printf("%d checks, %d failed\n", g_checks, g_fail);
  return g_fail != 0;
}
