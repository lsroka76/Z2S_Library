// Remote channels between processes: z2s_link.cpp + z2s_remote_link.cpp with
// real UDP and TCP on 127.0.0.x. "peer" is a second new gateway; "main" runs
// the checks. An older gateway is simulated by old_gateway.py.
#include <Arduino.h>
#include <Preferences.h>
#include <Z2S_remote_link.h>
#include <lwip/sockets.h>
#include <map>
#include "z2s_link.h"
#include "z2s_remote_link.h"

int g_log_level = 3;
int g_fail_task_create = 0;
HardwareSerialShim Serial;
uint8_t g_mac[6] = {2, 0, 0, 0, 0, 0};
uint32_t g_bind_ip;
char GatewayMDNSLocalName[12];
std::map<std::string, uint32_t> g_hosts;

static std::map<int, bool> relays;
static std::map<int, std::pair<int, int>> th;
static uint32_t th_ip = 0, longest = 0;
static int failed = 0;
#define CHECK(c) do { if (!(c)) { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static void run(uint32_t ms) {
  const uint32_t t = millis();
  while (millis() - t < ms) {
    const uint32_t s = millis();
    Z2S_linkLoop(); Z2S_remoteLinkLoop();
    longest = std::max(longest, (uint32_t)millis() - s);
    delay(3);
  }
}

int main(int, char **v) {
  setvbuf(stdout, nullptr, _IOLBF, 0);
  const bool peer = !strcmp(v[1], "peer");
  g_bind_ip = 0x7F000000u + (peer ? 32 : 31); g_mac[5] = peer ? 32 : 31;
  strcpy(GatewayMDNSLocalName, peer ? "peer" : "main");
  g_hosts = {{"main", htonl(0x7F00001F)}, {"peer", htonl(0x7F000020)}, {"old", htonl(0x7F000021)}, {"silent", htonl(0x7F000022)}};
  if (peer) { relays[9] = true; relays[10] = false; th[20] = {0, 0}; } else for (int c : {5, 6, 7}) relays[c] = false;
  Z2S_remoteLinkBegin({
    [](uint8_t c, bool *on) { auto i = relays.find(c); if (i == relays.end()) return false; *on = i->second; return true; },
    [](uint8_t c, bool on) { if (relays.count(c)) relays[c] = on; },
    [](uint8_t d, uint32_t ip, uint8_t, bool h, int32_t x) { if (!th.count(d)) return false; th_ip = ip; (h ? th[d].second : th[d].first) = x; return true; }});
  CHECK(!Z2S_remoteLink->ready() && Z2S_oldCommandsAllowed());
  CHECK(Z2S_setOldCommandsAllowed(false) && !Z2S_oldCommandsAllowed() && Z2S_setOldCommandsAllowed(true));
  CHECK(Z2S_linkSetKey("a key for the test"));
  run(50); CHECK(Z2S_remoteLink->ready() && Z2S_linkIsOpen());
  if (peer) {
    run(5000);
    CHECK(relays[9] == false && relays[10] == true && th[20] == std::make_pair(2150, 4500) && th_ip == htonl(0x7F00001F));
    CHECK(Z2S_remoteLink->relay(9, "127.0.0.31", 5, true)); run(1000); CHECK(relays[9]);
    run(8000);
  } else {
    Z2S_remoteLink->query(5, "peer", 9); run(700); CHECK(relays[5]);              // taken over
    Z2S_remoteLink->relay(5, "peer", 9, false); run(300); CHECK(!relays[5]);
    Z2S_remoteLink->relay(6, "127.0.0.32", 10, true); run(300); CHECK(relays[6]);
    Z2S_remoteLink->th(3, "peer", 20, false, 2150); Z2S_remoteLink->th(3, "peer", 20, true, 4500); run(300);
    Z2S_remoteLink->relay(7, "old", 3, true); Z2S_remoteLink->th(4, "old", 21, false, -512); Z2S_remoteLink->th(4, "old", 21, true, 4000);
    Z2S_remoteLink->relay(8, "silent", 1, true); Z2S_remoteLink->relay(11, "nobody", 1, true); Z2S_remoteLink->relay(12, "127.0.0.99", 1, true);
    run(13000); CHECK(relays[7] && relays[5]);
    CHECK(Z2S_linkSetKey(nullptr)); run(100); CHECK(!Z2S_remoteLink->ready() && !Z2S_linkIsOpen());
  }
  CHECK(longest < 100);                          // nothing waits in loop()
  printf("%s: %s (longest loop %u ms)\n", v[1], failed ? "FAILED" : "ok", longest);
  return failed != 0;
}

// Channels on displays: test_share_core.cpp
bool Z2S_isShareCommand(const uint8_t *, size_t) { return false; }
bool Z2S_isShareId(uint16_t) { return false; }
z2s_link::Status Z2S_shareReceived(uint32_t, const uint8_t *, size_t, uint32_t *) { return z2s_link::Status::BAD; }
void Z2S_shareFinished(uint16_t, z2s_link::Result, uint32_t) {}
void Z2S_shareBegin() {}
void Z2S_shareLoop() {}
