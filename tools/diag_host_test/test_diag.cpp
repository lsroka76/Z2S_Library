#include "../../examples/Z2S_Gateway/z2s_diag_core.h"

#include <cstdlib>
#include <string>

using namespace Z2S_Diag;

static int failed = 0;

static void check(bool ok, const char *what) {
  if (!ok) {
    printf("FAILED: %s\n", what);
    failed++;
  }
}

static Secrets secrets() {
  Secrets s = {};
  strcpy(s.guid, "0123456789ABCDEF0123456789ABCDEF");
  strcpy(s.auth_key, "FEDCBA9876543210FEDCBA9876543210");
  strcpy(s.ssid, "HomeNet_5G");
  strcpy(s.wifi_password, "s3cret-pass");
  strcpy(s.email, "user@example.com");
  return s;
}

static std::string hide(const char *text, const Secrets &s, bool cut = false) {
  char buf[512];
  snprintf(buf, sizeof(buf), "%s", text);
  hidePrivateData(buf, s, cut);
  return buf;
}

static void expectHide(const char *in, const char *want, const Secrets &s,
                       bool cut = false) {
  std::string got = hide(in, s, cut);
  if (got != want) {
    printf("FAILED: \"%s\"\n  got  \"%s\"\n  want \"%s\"\n", in, got.c_str(), want);
    failed++;
  }
}

static void testHide() {
  Secrets s = secrets(), none = {};

  expectHide("GUID: 0123456789ABCDEF0123456789ABCDEF", "GUID: ***", s);
  expectHide("GUID: 0123456789ABCDEF0123456789ABCDEF", "GUID: ***", none);
  expectHide("<i>0123456789abcdef0123456789abcdef</i> x", "<i>***</i> x", s);
  expectHide("WiFi: establishing connection with SSID: \"HomeNet_5G\"",
             "WiFi: establishing connection with SSID: \"***\"", s);
  expectHide("connection with SSID: \"a\"b\"", "connection with SSID: \"***\"", none);
  expectHide("connection with SSID: \"a\"", "connection with SSID: \"*\"", none);
  expectHide("Connected BSSID: AA:BB:CC:DD:EE:FF", "Connected BSSID: ***", none);
  expectHide("p=s3cret-pass,s3cret-pass", "p=***,***", s);
  expectHide("mail USER@example.com!", "mail ***!", s);
  expectHide("x user@exa", "x ***", s, true);
  expectHide("x user@exa", "x user@exa", s, false);
  expectHide("x 0123456789AB", "x ***", s, true);
  expectHide("HTTP #3 GET api.host.pl/v1/KEY123 -> 200 (5 B)",
             "HTTP #3 GET api.host.pl/*** -> 200 (5 B)", none);
  expectHide("HTTP #3: out of memory", "HTTP #3: out of memory", none);
  expectHide("Unknown model _TZE200_abc::TS0601, no binding is possible",
             "Unknown model _TZE200_abc::TS0601, no binding is possible", s);

  expectHide("SwitchBot device token: abcdef0123 (10)",
             "SwitchBot device token: ***", none);
  expectHide("Z2S_SOLAR_LOCATION = 52.41,16.93,1,1",
             "Z2S_SOLAR_LOCATION = ***", none);

  // a network called like a word of the log is hidden only where it is named
  Secrets shorty = {};
  strcpy(shorty.ssid, "Supla");
  expectHide("Supla: SSID: \"Supla\"", "Supla: SSID: \"***\"", shorty);
  expectHide("", "", s);
}

static void testClean() {
  char out[64];
  size_t n = appendClean(out, sizeof(out), 0, "\n\r---\n\rab\x01\n\r");
  check(std::string(out, n) == "---\r\n  ab.\r\n", "multi-line");
  n = appendClean(out, sizeof(out), 0, "");
  check(std::string(out, n) == "\r\n", "empty");
  std::string big(200, 'x');
  n = appendClean(out, sizeof(out), 0, big.c_str());
  check((n == sizeof(out)) && (out[n - 1] == '\n'), "cut to size");
  std::string breaks;
  for (int i = 0; i < 60; i++) breaks += "a\n";
  n = appendClean(out, sizeof(out), 0, breaks.c_str());
  check((n <= sizeof(out)) && (out[n - 1] == '\n'), "cut at a line break");
}

static void testRing() {
  static Ring r;
  memset(&r, 0xA5, sizeof(r));
  check(!ringValid(r), "random content is refused");
  ringReset(r);
  check(ringValid(r) && !ringUsed(r), "reset");

  std::string in, out;
  srand(1);
  for (int i = 0; i < 2000; i++) {
    std::string line(1 + rand() % 300, 'a' + i % 26);
    if (ringPush(r, line.data(), line.size())) in += line;
    check(ringValid(r), "valid while running");
    if (rand() % 3 == 0) {
      const char *p;
      size_t n = ringPeek(r, p);
      n = n ? 1 + rand() % n : 0;
      out.append(p, n);
      ringDrop(r, n);
    }
  }
  const char *p;
  while (size_t n = ringPeek(r, p)) {
    out.append(p, n);
    ringDrop(r, n);
  }
  check(in == out, "what goes in comes out");

  ringReset(r);
  std::string full(RING_SIZE, 'z');
  check(ringPush(r, full.data(), full.size()), "exactly full");
  check(!ringPush(r, "x", 1), "no overwrite when full");
  check(ringUsed(r) == RING_SIZE, "used when full");
  r.h.head += 1;
  check(!ringValid(r), "more used than the size is refused");
}

int main() {
  testHide();
  testClean();
  testRing();
  printf(failed ? "%d check(s) FAILED\n" : "diag host test OK\n", failed);
  return failed ? 1 : 0;
}
