// Host test of z2s.http with verify = true (z2s_tls_verify.cpp): real BearSSL
// against local HTTPS servers with a private CA. Run by run_sim.sh.
#include <WiFi.h>
#include <fstream>
#include <sstream>
#include <string>
#include "z2s_http.h"
#include "z2s_lua_engine.h"
#include "z2s_tls_verify.h"
#include "z2s_tls_roots.h"
#include "z2s_clock.h"
#include "z2s_secrets.h"
#include "z2s_secrets_core.h"
#include <z2s_little_fs.h>
#include <Z2S_custom_actions_events.h>
extern "C" size_t __sanitizer_get_current_allocated_bytes(void);

int g_log_level = 1;
size_t g_fake_free = 200000, g_fake_largest = 100000;
int g_fail_task_create = 0;
WiFiShim WiFi;
HardwareSerialShim Serial;

static int g_fail = 0, g_checks = 0;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fail++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static std::string readFile(const char *name) {
  std::ifstream f(name);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}

struct Answer { int status = -1; std::string err, body; uint32_t ms = 0; uint16_t tls_rx = 0; };

static Answer get(const std::string &url, bool verify = true, const char *headers = nullptr) {
  Z2S_HttpSpec s{};
  s.url = url.c_str();
  s.timeout_s = 10;
  s.verify = verify;
  if (headers) { s.headers = headers; s.headers_len = strlen(headers); }
  Answer a;
  const char *err = nullptr;
  uint8_t id = Z2S_httpSubmit(s, &err);
  if (!id) { a.err = err; return a; }
  for (uint32_t t0 = millis(); millis() - t0 < 30000; delay(2)) {
    Z2S_LuaEvent ev;
    if (!Z2S_LuaEngine::instance().takeEvent(ev)) continue;
    Z2S_HttpResult *r = Z2S_httpTake(ev.watch_slot);
    if (!r) continue;
    a.status = r->status; a.err = r->err; a.ms = r->ms; a.tls_rx = r->tls_rx;
    if (r->body) a.body = r->body;
    Z2S_httpFreeResult(r);
    return a;
  }
  a.err = "no result";
  return a;
}

static void refused(const char *what, const std::string &url, const char *want) {
  Answer a = get(url);
  printf("  %-34s %d '%s' (%u ms)\n", what, a.status, a.err.c_str(), a.ms);
  CHECK(a.status <= 0 && a.body.empty());
  CHECK(a.err.find(want) != std::string::npos);
}

// Every built-in root must accept its own (self-signed) certificate, which
// proves name and key were copied right. argv: Mozilla's list in PEM.
static void roots(const char *pem_file) {
  const std::string pem = readFile(pem_file);
  z2s_tls::Anchors all;
  CHECK(all.parsePem(pem.c_str()));
  size_t found = 0;
  for (size_t k = 0; k < z2s_tls_roots::COUNT; k++) {
    const br_x509_trust_anchor &a = z2s_tls_roots::ANCHORS[k];
    bool hit = false;
    for (size_t j = 0; j < all.count && !hit; j++) {
      const br_x509_trust_anchor &b = all.ta[j];
      if (a.dn.len != b.dn.len || memcmp(a.dn.data, b.dn.data, a.dn.len) ||
          a.pkey.key_type != b.pkey.key_type || a.flags != b.flags) continue;
      if (a.pkey.key_type == BR_KEYTYPE_RSA)
        hit = a.pkey.key.rsa.nlen == b.pkey.key.rsa.nlen && a.pkey.key.rsa.elen == b.pkey.key.rsa.elen &&
              !memcmp(a.pkey.key.rsa.n, b.pkey.key.rsa.n, a.pkey.key.rsa.nlen) &&
              !memcmp(a.pkey.key.rsa.e, b.pkey.key.rsa.e, a.pkey.key.rsa.elen);
      else
        hit = a.pkey.key.ec.curve == b.pkey.key.ec.curve && a.pkey.key.ec.qlen == b.pkey.key.ec.qlen &&
              !memcmp(a.pkey.key.ec.q, b.pkey.key.ec.q, a.pkey.key.ec.qlen);
    }
    if (hit) found++; else printf("  root %zu not in the list\n", k);
  }
  printf("  %zu of %zu built-in roots match\n", found, z2s_tls_roots::COUNT);
  CHECK(found == z2s_tls_roots::COUNT);
}

int main(int argc, char **argv) {
  const std::string GOOD  = "https://localhost:18450";   // CA -> intermediate -> localhost
  const std::string EC    = "https://localhost:18451";   // the same with EC keys
  const std::string OTHER = "https://localhost:18452";   // certificate for other.example
  const std::string BIG   = "https://localhost:18453";   // Go, no MFL
  const std::string SELF  = "https://localhost:18443";   // self-signed
  const std::string PLAIN = "http://localhost:18080";
  const std::string ca = readFile("ca.crt") + readFile("caec.crt");

  printf("-- without the own CA\n");
  refused("private CA", GOOD + "/json", "not from a trusted CA");
  refused("self-signed", SELF + "/json", "not from a trusted CA");
  CHECK(get(SELF + "/json", false).status == 200);   // unchecked requests work as before
  CHECK(get(GOOD + "/json", false).status == 200);

  printf("-- own CA file\n");
  size_t n = 0;
  CHECK(Z2S_caSave("hello", 5) == Z2S_CaResult::NOT_A_CA);
  const std::string leaf = readFile("good.crt");
  CHECK(Z2S_caSave(leaf.c_str(), leaf.size()) == Z2S_CaResult::NOT_A_CA);
  const std::string cut = ca.substr(0, ca.size() - 200);
  CHECK(Z2S_caSave(cut.c_str(), cut.size()) == Z2S_CaResult::NOT_A_CA);
  const std::string lots(Z2S_CA_FILE_MAX + 1, '\n');
  CHECK(Z2S_caSave(lots.c_str(), lots.size()) == Z2S_CaResult::TOO_BIG);
  CHECK(g_files.empty());
  CHECK(Z2S_caSave(ca.c_str(), ca.size(), &n) == Z2S_CaResult::OK && n == 2);

  printf("-- with the own CA\n");
  Answer a;
  for (const std::string &u : {GOOD, EC, BIG}) {
    a = get(u + "/json");
    printf("  %s: %d '%s' rx %u\n", u.c_str(), a.status, a.err.c_str(), a.tls_rx);
    CHECK(a.status == 200 && a.err.empty() && a.body.find("Clear") != std::string::npos);
  }
  a = get(BIG + "/big");             // checked again on the 16 KB connection
  CHECK(a.status == 200 && a.tls_rx == 16384);
  refused("certificate for another host", OTHER + "/json", "another host name");
  refused("IP address instead of the name", "https://127.0.0.1:18453/json", "another host name");
  refused("self-signed", SELF + "/json", "not from a trusted CA");

  printf("-- redirects\n");
  CHECK(get(GOOD + "/redirect").status == 200);
  refused("to http://", GOOD + "/redirect-to?" + PLAIN + "/json", "redirect to http://");
  refused("to an untrusted server", GOOD + "/redirect-to?" + SELF + "/json", "not from a trusted CA");
  CHECK(get(PLAIN + "/json").err.find("https://") != std::string::npos);

  printf("-- stored keys\n");
  CHECK(!Z2S_secretSave("api", "localhost", "s3cret/&+ x"));
  CHECK(!Z2S_secretSave("else", "other.example", "not-for-you"));
  CHECK(Z2S_secretSave("bad name", "localhost", "x"));
  CHECK(Z2S_secretSave("n", "https://localhost", "x"));
  CHECK(Z2S_secretSave("n", "localhost", "a\r\nX: y"));
  CHECK(Z2S_secretSave("n", "localhost", ""));
  CHECK(Z2S_secretSave("n", "localhost", std::string(513, 'x').c_str()));
  const char *AUTH = "Authorization: Bearer {{api}}\r\n";
  a = get(GOOD + "/echo", false, AUTH);     // the check is on without verify
  CHECK(a.status == 200 && a.body.find("\"auth\": \"Bearer s3cret/&+ x\"") != std::string::npos);
  a = get(GOOD + "/echo?key={{api}}&b={{&c=}}");
  CHECK(a.status == 200 && a.body.find("key=s3cret%2F%26%2B%20x&b={{&c=}}") != std::string::npos);
  auto keyFails = [&](const std::string &url, const char *h, const char *want) {
    Answer x = get(url, false, h);
    printf("  %-34s %d '%s'\n", want, x.status, x.err.c_str());
    CHECK(x.status <= 0 && x.body.empty() && x.err.find(want) != std::string::npos);
  };
  keyFails(SELF + "/echo", AUTH, "not from a trusted CA");
  keyFails(PLAIN + "/echo", AUTH, "https://");
  keyFails(GOOD + "/echo", "A: {{else}}\r\n", "else is for another host");
  keyFails(GOOD + "/echo", "A: {{none}}\r\n", "none is not stored");
  keyFails(GOOD + "/echo?k={{else}}", nullptr, "else is for another host");
  keyFails(GOOD + "/redirect-to?" + PLAIN + "/echo", AUTH, "redirect to http://");
  a = get(GOOD + "/redirect-to?" + EC + "/echo", false, AUTH);   // another origin: no headers
  CHECK(a.status == 200 && a.body.find("\"auth\": null") != std::string::npos);
  a = get(GOOD + "/redirect-to?/echo", false, AUTH);
  CHECK(a.status == 200 && a.body.find("Bearer s3cret") != std::string::npos);
  CHECK(!Z2S_secretSave("api", "LOCALHOST", "new"));             // replaced, case of the host ignored
  a = get(GOOD + "/echo", false, AUTH);
  CHECK(a.status == 200 && a.body.find("\"Bearer new\"") != std::string::npos);
  const std::string longest(512, 'k');
  CHECK(!Z2S_secretSave("long", "localhost", longest.c_str()));
  a = get(GOOD + "/echo", false, "Authorization: {{long}}\r\n");
  CHECK(a.status == 200 && a.body.find(longest) != std::string::npos);
  keyFails(GOOD + "/echo", "A: {{long}}{{long}}{{long}}\r\n", "too long");
  for (int k = 0; k < 5; k++) CHECK(!Z2S_secretSave(("k" + std::to_string(k)).c_str(), "h", "v"));
  CHECK(Z2S_secretSave("k9", "h", "v"));                          // 8 are stored
  CHECK(!Z2S_secretSave("k4", "h", "w"));
  CHECK(Z2S_secretDelete("k9") && !Z2S_secretDelete("k4") && Z2S_secretDelete("k4"));
  CHECK(!Z2S_secretSave("big1", "h", longest.c_str()));
  g_files["lua_keys.z2s"] = "api\tlocalhost\n";                  // damaged line
  keyFails(GOOD + "/echo", AUTH, "api is not stored");
  g_fs_broken = true;
  keyFails(GOOD + "/echo", AUTH, "can't read the stored keys");
  g_fs_broken = false;
  CHECK(!Z2S_secretDelete(nullptr) && !g_files.count("lua_keys.z2s") && !Z2S_secretDelete(nullptr));
  CHECK(!Z2S_secretSave("api", "localhost", "abc"));              // for the leak check below

  printf("-- clock\n");
  Z2S_Clock::offset = 3650L * 86400;
  refused("ten years later", GOOD + "/json", "expired");
  Z2S_Clock::offset = -5 * 86400;
  refused("five days ago", GOOD + "/json", "not valid yet");
  Z2S_Clock::offset = 0;
  Z2S_Clock::unset = true;
  refused("no clock", GOOD + "/json", "clock is not set");
  CHECK(get(GOOD + "/json", false).status == 200);
  Z2S_Clock::unset = false;

  printf("-- broken CA file, low memory\n");
  g_fs_broken = true;
  refused("file system error", GOOD + "/json", "can't read the own CA file");
  g_fs_broken = false;
  g_files["lua_ca.pem"] = "damaged";
  refused("damaged file", GOOD + "/json", "can't read the own CA file");
  g_files["lua_ca.pem"] = ca;
  g_fake_free = 24 * 1024 + 8192 + 4096 + 1024 + 389 + 4096 + 1000;   // enough only without the check
  CHECK(get(GOOD + "/json", false).status == 200);
  refused("low memory", GOOD + "/json", "low memory");
  g_fake_free = 200000;

  printf("-- no leak\n");
  size_t h0 = 0;
  for (int k = 0; k < 40; k++) {
    get(k % 2 ? GOOD + "/json" : OTHER + "/json");
    get(GOOD + "/redirect?{{api}}", true, AUTH);
    if (k == 5) { delay(50); h0 = __sanitizer_get_current_allocated_bytes(); }
  }
  delay(50);
  const long diff = (long)__sanitizer_get_current_allocated_bytes() - (long)h0;
  printf("  heap difference after 34 more requests: %ld B\n", diff);
  CHECK(diff < 1024);

  CHECK(!Z2S_secretDelete("api"));
  CHECK(Z2S_caSave("", 0) == Z2S_CaResult::OK && g_files.empty());
  CHECK(Z2S_caSave("", 0) == Z2S_CaResult::OK);
  refused("own CA removed", GOOD + "/json", "not from a trusted CA");

  if (argc > 1) {
    printf("-- built-in roots\n");
    roots(argv[1]);
  }
  delay(200);
  printf("%d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
