// Host test of the remote channels (examples/Z2S_Gateway/z2s_remote_core.h):
// gateways with the real link engine on a simulated network. Relay pairs must
// end up equal, whatever gets lost, restarted or switched at the same time.
#include <bssl/bearssl_hash.h>
#include <bssl/bearssl_hmac.h>
#include <algorithm>
#include <cstdio>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>
#include "z2s_remote_core.h"
using z2s_link::Engine;
using namespace z2s_remote;

static int g_fail = 0, g_checks = 0;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fail++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static std::mt19937 g_rng(1);
static uint32_t g_now = 0xFFFF0000u;            // the clock wraps during the test
static uint64_t g_ms = 1790000000000ull;        // Unix time

struct Packet { uint32_t at, from, to; std::vector<uint8_t> d; };
struct Net { std::vector<Packet> air; int loss = 0, dup = 0; uint32_t delay = 5; };
struct Gw;
static std::map<uint32_t, Gw *> g_gws;

struct Gw {
  struct LinkSide : z2s_link::Port {
    Gw &g; explicit LinkSide(Gw &x) : g(x) {}
    void send(uint32_t to, const uint8_t *d, size_t n) override { g.sendPacket(to, d, n); }
    void random(uint8_t *o, size_t n) override { while (n--) *o++ = (uint8_t)g_rng(); }
    bool mac(const uint8_t *d, size_t n, uint8_t o[32]) override {
      uint8_t k[32]; memset(k, g.key, 32);
      br_hmac_key_context kc; br_hmac_context c;
      br_hmac_key_init(&kc, &br_sha256_vtable, k, 32);
      br_hmac_init(&c, &kc, 0); br_hmac_update(&c, d, n); br_hmac_out(&c, o);
      return true;
    }
    Lookup resolve(const char *to, uint32_t &ip) override { return find(to, ip) ? Lookup::FOUND : Lookup::FAILED; }
    void forget(const char *) override {}
    Status received(uint32_t, const z2s_link::Message &) override { g.lua++; return Status::OK; }
    Status command(uint32_t ip, const uint8_t id[6], const uint8_t *d, size_t n, uint32_t *x) override {
      return g.ch->received(ip, id, d, n, x);
    }
    void finished(uint16_t id, Result r, uint32_t x) override { if (id & COMMAND_ID) g.ch->finished(id, r, x, g_now); else g.lua_done++; }
  } link{*this};
  struct ChannelSide : Port {
    Gw &g; explicit ChannelSide(Gw &x) : g(x) {}
    Link link() override { return !g.key ? Link::OFF : g.wait ? Link::WAIT : Link::READY; }
    bool submit(const char *to, const uint8_t *d, size_t n, uint16_t id) override {
      auto *o = Engine::make(id, to, d, n, z2s_link::COMMAND);
      if (g.e->submit(o)) return true;
      free(o); return false;
    }
    bool tcpStart(const char *to, const char *l) override { CHECK(!g.tcp_busy); g.tcp_busy = true; g.tcp_to = to; g.tcp_line = l; g.tcp_ms = g_now; g.tcp_tries++; return true; }
    Tcp tcpPoll() override;
    uint32_t clock() override { return g.has_clock ? (uint32_t)((g_ms + (int64_t)g.clock_off) / 1000) : 0; }
    bool relayGet(uint8_t c, bool *on) override { auto i = g.relays.find(c); if (i == g.relays.end()) return false; *on = i->second; return true; }
    void relaySet(uint8_t c, bool on) override { auto i = g.relays.find(c); if (i != g.relays.end()) { if (i->second != on) g.changes++; i->second = on; } }
    bool thSet(uint32_t, const Command &c) override {
      if (!g.th.count(c.dst)) return false;
      g.th_messages++;
      if (c.flags & HAS_TEMP) g.th[c.dst].first = c.a;
      if (c.flags & HAS_HUMI) g.th[c.dst].second = c.b;
      return true;
    }
    void log(const char *, uint8_t, uint8_t, const char *t) override { g.logs.push_back(t); }
  } side{*this};

  Net &net; uint32_t ip; uint8_t key; uint8_t id[6];
  bool up = true, wait = false, has_clock = true, old = false, accepts_tcp = true; int64_t clock_off = 0;
  std::map<uint8_t, bool> relays; std::map<uint8_t, std::pair<int, int>> th;
  int lua = 0, lua_done = 0, changes = 0, th_messages = 0, tcp_tries = 0, tcp_got = 0;
  std::vector<std::string> logs;
  bool tcp_busy = false; std::string tcp_to, tcp_line; uint32_t tcp_ms = 0;
  std::unique_ptr<Engine> e; std::unique_ptr<Channels> ch;

  static std::string name(uint32_t ip) { return "gw" + std::to_string(ip); }
  static bool find(const std::string &to, uint32_t &ip) { for (auto &g : g_gws) if (name(g.first) == to) { ip = g.first; return true; } return false; }
  Gw(Net &n, uint32_t i, uint8_t k = 7) : net(n), ip(i), key(k) { for (int j = 0; j < 6; j++) id[j] = (uint8_t)i; g_gws[i] = this; restart(); }
  ~Gw() { g_gws.erase(ip); }
  void restart() { e.reset(new Engine(link, id)); ch.reset(new Channels(side, id)); tcp_busy = false; }
  void sendPacket(uint32_t to, const uint8_t *d, size_t n) {
    for (int k = 0; k < 1 + ((int)(g_rng() % 100) < net.dup); k++)
      if ((int)(g_rng() % 100) >= net.loss) net.air.push_back({g_now + (uint32_t)(g_rng() % (net.delay + 1)), ip, to, {d, d + n}});
  }
  void press(uint8_t c, uint32_t peer, uint8_t dst, bool on) { ch->relay(c, name(peer).c_str(), dst, on, g_now); }
  void ask(uint8_t c, uint32_t peer, uint8_t dst) { ch->query(c, name(peer).c_str(), dst, g_now); }
  void temp(uint8_t c, uint32_t peer, uint8_t dst, int v) { ch->temperature(c, name(peer).c_str(), dst, v, g_now); }
  void humi(uint8_t c, uint32_t peer, uint8_t dst, int v) { ch->humidity(c, name(peer).c_str(), dst, v, g_now); }
};

Port::Tcp Gw::ChannelSide::tcpPoll() {
  if (g_now - g.tcp_ms < 30) return Tcp::PENDING;
  uint32_t ip = 0;
  Gw *o = find(g.tcp_to, ip) ? g_gws[ip] : nullptr;
  if (!o || !o->up || !g.up || !o->accepts_tcp) { if (g_now - g.tcp_ms < 2000) return Tcp::PENDING; g.tcp_busy = false; return Tcp::FAILED; }
  g.tcp_busy = false; o->tcp_got++;
  unsigned cmd, dst, src; long v;                // like loop() in Z2S_Gateway.ino
  const char *p = g.tcp_line.c_str();
  CHECK(!strncmp(p, "Z2SCMD", 6) && g.tcp_line.back() == '\n');
  if (sscanf(p, "Z2SCMD%2u%3u%8ld", &cmd, &dst, &v) == 3 && cmd <= 1) {
    CHECK(strlen(p) == 20);
    if (o->relays.count(dst)) { o->relays[dst] = cmd; if (!o->old) o->ch->relayChanged(dst); }
  } else if (sscanf(p, "Z2SCMD%2u%3u%3u%8ld", &cmd, &dst, &src, &v) == 4 && o->th.count(dst)) {
    if (cmd == 16) o->th[dst].first = v; else o->th[dst].second = v;
  }
  return Tcp::OK;
}

static void run(Net &net, uint32_t ms) {
  for (uint32_t t = 0; t < ms; t += 10, g_now += 10, g_ms += 10) {
    std::vector<Packet> due;
    for (size_t k = 0; k < net.air.size();)
      if ((int32_t)(g_now - net.air[k].at) >= 0) { due.push_back(net.air[k]); net.air.erase(net.air.begin() + k); } else k++;
    std::shuffle(due.begin(), due.end(), g_rng);
    for (auto &p : due) { auto i = g_gws.find(p.to); if (i != g_gws.end() && i->second->up && !i->second->old && i->second->key)
      i->second->e->onPacket(p.from, p.d.data(), p.d.size(), g_now); }
    for (auto &g : g_gws) if (g.second->up) { g.second->e->loop(g_now); g.second->ch->loop(g_now); }
  }
}

static void relays() {
  Net net; Gw a(net, 1), b(net, 2); a.relays[5] = b.relays[9] = false;
  a.press(5, 2, 9, true); CHECK(!a.relays[5]); run(net, 100);
  CHECK(a.relays[5] && b.relays[9]);                            // confirmed, no echo
  run(net, 2000); CHECK(a.changes == 1 && b.changes == 1 && net.air.empty());
  b.press(9, 1, 5, false); run(net, 100); CHECK(!a.relays[5] && !b.relays[9]);
  // quickly on, off, on
  a.press(5, 2, 9, true); a.press(5, 2, 9, false); run(net, 20); a.press(5, 2, 9, true); run(net, 200);
  CHECK(a.relays[5] && b.relays[9]);
  // no such channel: said once, nothing repeated
  a.relays[6] = false; a.press(6, 2, 77, true); run(net, 100); CHECK(a.logs.size() == 1 && a.logs[0] == "no such channel there" && !a.relays[6]);
  run(net, 200000); CHECK(a.logs.size() == 1 && a.tcp_tries == 0);
  // the other one is off for 10 minutes; the newest state arrives
  b.up = false; a.press(5, 2, 9, false); run(net, 100000); a.press(5, 2, 9, true); run(net, 100000); a.press(5, 2, 9, false); run(net, 400000);
  CHECK(a.relays[5] && b.relays[9]);                            // not confirmed yet
  b.up = true; run(net, 66000); CHECK(!a.relays[5] && !b.relays[9]);
  // one way: b's relay points nowhere
  b.relays[8] = false; a.relays[7] = false; a.press(7, 2, 8, true); run(net, 100); CHECK(b.relays[8] && a.relays[7]);
}

static void restarts() {
  Net net; Gw a(net, 1), b(net, 2); a.relays[5] = b.relays[9] = false;
  // switched while the other one is restarting
  for (int first = 0; first < 2; first++) {
    Gw &x = first ? a : b, &y = first ? b : a; uint8_t cx = first ? 5 : 9, cy = first ? 9 : 5;
    x.up = false; y.press(cy, x.ip, cx, true); run(net, 7000);
    x.restart(); x.up = true; x.relays[cx] = false; x.ask(cx, y.ip, cy); run(net, 70000);
    CHECK(a.relays[5] && b.relays[9]);
    x.restart(); x.relays[cx] = false; x.ask(cx, y.ip, cy); run(net, 300); CHECK(x.relays[cx] && y.relays[cy]);
    x.restart(); x.has_clock = false; x.relays[cx] = false; x.press(cx, y.ip, cy, false); run(net, 500);   // no clock yet
    CHECK(!a.relays[5] && !b.relays[9]); x.has_clock = true;
  }
  // both restart with different states: equal afterwards, a's state wins
  for (int s = 0; s < 40; s++) {
    a.restart(); b.restart(); a.relays[5] = s & 1; b.relays[9] = !(s & 1);
    if (s & 2) { a.ask(5, 2, 9); run(net, 10 * (g_rng() % 4)); b.ask(9, 1, 5); } else { b.ask(9, 1, 5); run(net, 10 * (g_rng() % 4)); a.ask(5, 2, 9); }
    run(net, 500); CHECK(a.relays[5] == (bool)(s & 1) && b.relays[9] == a.relays[5]);
  }
  // one restarts, nothing was ever switched: it follows the other one
  for (int s = 0; s < 4; s++) {
    a.restart(); b.restart(); a.relays[5] = b.relays[9] = s & 1; a.ask(5, 2, 9); b.ask(9, 1, 5); run(net, 500);
    Gw &x = s & 2 ? a : b; x.restart(); if (s & 2) { a.relays[5] = !(s & 1); a.ask(5, 2, 9); } else { b.relays[9] = !(s & 1); b.ask(9, 1, 5); }
    run(net, 500); CHECK(a.relays[5] == (bool)(s & 1) && b.relays[9] == a.relays[5]);
  }
  // no socket yet: waits, does not go to TCP
  a.restart(); b.restart(); a.tcp_tries = 0; a.wait = true; a.up = false; b.press(9, 1, 5, true); run(net, 200); a.up = true; a.relays[5] = false; a.ask(5, 2, 9); run(net, 5000); a.wait = false; run(net, 500);
  CHECK(a.relays[5] && b.relays[9] && a.tcp_tries == 0);
}

static void crossing() {
  for (int clock = 0; clock < 2; clock++) {
    Net net; Gw a(net, 1), b(net, 2); a.relays[5] = b.relays[9] = false; a.has_clock = b.has_clock = clock;
    for (int k = 0; k < 400; k++) {
      net.delay = g_rng() % 60; net.loss = k % 2 ? 30 : 0; net.dup = k % 3 ? 20 : 0;
      bool s = g_rng() & 1; a.press(5, 2, 9, s); run(net, 10 * (g_rng() % 8)); b.press(9, 1, 5, !s); run(net, 90000);
      CHECK(a.relays[5] == b.relays[9]);
      // and a later press always counts
      net.loss = 0; Gw &x = k & 1 ? a : b; bool n = g_rng() & 1; if (k & 1) x.press(5, 2, 9, n); else x.press(9, 1, 5, n);
      run(net, 1000); CHECK(a.relays[5] == n && b.relays[9] == n);
    }
  }
  // apart: the later change wins, even after more changes on the other side
  Net net; Gw a(net, 1), b(net, 2); a.relays[5] = b.relays[9] = false;
  a.accepts_tcp = b.accepts_tcp = false;
  net.loss = 100; for (int k = 0; k < 5; k++) { a.press(5, 2, 9, true); run(net, 3000); } b.press(9, 1, 5, false); run(net, 20000);
  net.loss = 0; run(net, 130000); CHECK(!a.relays[5] && !b.relays[9]);
}

static void soak() {
  for (int seed = 0; seed < 30; seed++) {
    Net net; net.loss = 25; net.dup = 25; net.delay = 80;
    Gw a(net, 1), b(net, 2), c(net, 3); std::vector<Gw *> g{&a, &b, &c};
    // pairs: a.1-b.1, a.2-c.2, b.3-c.3
    struct P { Gw *x, *y; uint8_t ch; } ps[] = {{&a, &b, 1}, {&a, &c, 2}, {&b, &c, 3}};
    for (auto &p : ps) p.x->relays[p.ch] = p.y->relays[p.ch] = false;
    for (int k = 0; k < 150; k++) {
      auto &p = ps[g_rng() % 3]; Gw *x = p.x, *y = p.y; if (g_rng() & 1) std::swap(x, y);
      if (x->up) x->press(p.ch, y->ip, p.ch, g_rng() & 1);
      if (g_rng() % 12 == 0) { Gw *r = g[g_rng() % 3]; r->up = !r->up; if (r->up && (g_rng() & 1)) { r->restart(); for (auto &q : ps) if (q.x == r) r->ask(q.ch, q.y->ip, q.ch); else if (q.y == r) r->ask(q.ch, q.x->ip, q.ch); } }
      run(net, g_rng() % 8000);
    }
    for (auto *r : g) r->up = true;
    net.loss = net.dup = 0; run(net, 200000);
    for (auto &p : ps) CHECK(p.x->relays[p.ch] == p.y->relays[p.ch]);
    int waiting = 0; for (auto *r : g) waiting += r->e->pending(); CHECK(!waiting);
  }
}

static void temperatures() {
  Net net; Gw a(net, 1), b(net, 2); b.th[20] = {0, 0}; b.th[21] = {0, 0};
  a.temp(3, 2, 20, 2150); a.humi(3, 2, 20, 4500); run(net, 200);
  CHECK(b.th[20] == std::make_pair(2150, 4500) && b.th_messages == 1);      // one message
  a.temp(3, 2, 20, -500); run(net, 200); CHECK(b.th[20] == std::make_pair(-500, 4500));
  // many channels at once: scripts still get their places
  for (int c = 30; c < 60; c++) { a.temp(c, 2, 21, c); }
  run(net, 60);
  for (int k = 0; k < z2s_link::MAX_PENDING; k++) {
    z2s_link::Value v; uint8_t p[z2s_link::PAYLOAD_MAX]; size_t n = z2s_link::encodePayload(p, "a", "n", v);
    CHECK(a.e->submit(Engine::make(1, "gw2", p, n)));
  }
  run(net, 3000); CHECK(b.lua == z2s_link::MAX_PENDING && b.th_messages == 32);
  // the other gateway is off: few packets, the newest value comes first
  b.up = false; for (int k = 0; k < 60; k++) { a.temp(3, 2, 20, k); a.temp(4, 2, 21, 100 + k); run(net, 5000); CHECK(a.e->pending() <= 1); }
  int m = b.th_messages; b.up = true; run(net, 65000); CHECK(b.th[20].first == 59 && b.th[21].first == 159 && b.th_messages - m <= 4);
}

static void oldFirmware() {
  Net net; Gw a(net, 1), b(net, 2); b.old = true; a.relays[5] = b.relays[9] = false; b.th[20] = {0, 0};
  a.press(5, 2, 9, true); run(net, 5600); CHECK(a.relays[5] && b.relays[9] && b.tcp_got == 1);
  a.press(5, 2, 9, false); run(net, 100); CHECK(!a.relays[5] && !b.relays[9] && b.tcp_got == 2);   // TCP at once
  a.temp(3, 2, 20, 2150); a.humi(3, 2, 20, 4500); run(net, 300); CHECK(b.th[20] == std::make_pair(2150, 4500));
  // regular values do not keep TCP alive for ever: updated firmware is found
  b.old = false; b.accepts_tcp = false;
  for (int k = 0; k < 140; k++) { a.temp(3, 2, 20, k); run(net, 5000); }
  CHECK(b.th[20].first == 139);
  // old commands refused, other key: repeated without end, but never done
  Gw c(net, 3, 9); c.relays[1] = false; c.accepts_tcp = false; a.relays[6] = false; a.press(6, 3, 1, true); run(net, 200000);
  CHECK(!c.relays[1] && !a.relays[6] && a.tcp_tries >= 3);
  c.key = 7; c.restart(); run(net, 65000); CHECK(c.relays[1] && a.relays[6]);
  // key removed: nothing is left over
  b.up = false; a.press(5, 2, 9, true); run(net, 1000); a.key = 0; run(net, 100000); a.key = 7; b.up = true; run(net, 70000); CHECK(!b.relays[9]);
}

static void garbage() {
  Net net; Gw a(net, 1); a.relays[1] = false; uint8_t id[6] = {}; uint32_t x;
  for (int k = 0; k < 200000; k++) { uint8_t r[20]; size_t n = g_rng() % 21; for (auto &q : r) q = g_rng() % 5; std::vector<uint8_t> v(r, r + n); a.ch->received(1, id, v.data(), n, &x); }
  for (int k = 0; k < 3000; k++) a.ch->finished((uint16_t)g_rng(), Result::OK, 0, g_now);
}

int main() {
  relays(); restarts(); crossing(); soak(); temperatures(); oldFirmware(); garbage();
  printf("%d checks, %d failed\n", g_checks, g_fail);
  return g_fail != 0;
}
