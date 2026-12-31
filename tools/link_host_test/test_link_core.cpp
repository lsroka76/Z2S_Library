// Host test of the gateway link protocol (examples/Z2S_Gateway/z2s_link_core.h):
// engines on a simulated network that loses, repeats, delays and reorders
// packets, plus replayed and forged ones.
#include <bssl/bearssl_hash.h>
#include <bssl/bearssl_hmac.h>
#include <cstdio>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>
#include "z2s_link_core.h"
using namespace z2s_link;

static int g_fail = 0, g_checks = 0;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fail++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static std::mt19937 g_rng(1);
static uint32_t g_now = 0xFFFFF000u;            // the clock wraps during the test

struct Packet { uint32_t at, from, to; std::vector<uint8_t> d; };

struct Net {
  std::vector<Packet> air, log;
  int loss = 0, dup = 0; uint32_t delay = 5;   // percent, ms
  void send(uint32_t from, uint32_t to, const uint8_t *d, size_t n) {
    Packet p{0, from, to, {d, d + n}};
    log.push_back(p);
    int copies = 1 + ((int)(g_rng() % 100) < dup);
    for (int k = 0; k < copies; k++) {
      if ((int)(g_rng() % 100) < loss) continue;
      p.at = g_now + g_rng() % (delay + 1);
      air.push_back(p);
    }
  }
};

struct Got { std::string from, name, text; Value v; };

struct Gw : Port {
  Net &net; uint32_t ip; uint8_t key; uint8_t id[6];
  std::map<std::string, uint32_t> hosts;
  std::vector<Got> got; std::vector<std::pair<uint32_t, int32_t>> fasts; std::map<uint16_t, Result> results;
  Status answer = Status::OK; int lookups_pending = 0, forgotten = 0;
  std::unique_ptr<Engine> e;
  Gw(Net &n, uint32_t i, uint8_t k) : net(n), ip(i), key(k) {
    for (int j = 0; j < 6; j++) id[j] = (uint8_t)(i + j);
    restart();
  }
  void restart() { e.reset(new Engine(*this, id)); }
  void send(uint32_t to, const uint8_t *d, size_t n) override { net.send(ip, to, d, n); }
  void random(uint8_t *o, size_t n) override { while (n--) *o++ = (uint8_t)g_rng(); }
  bool mac(const uint8_t *d, size_t n, uint8_t o[32]) override {
    uint8_t k[32]; memset(k, key, 32);
    br_hmac_key_context kc; br_hmac_context c;
    br_hmac_key_init(&kc, &br_sha256_vtable, k, 32);
    br_hmac_init(&c, &kc, 0); br_hmac_update(&c, d, n); br_hmac_out(&c, o);
    return true;
  }
  Lookup resolve(const char *to, uint32_t &o) override {
    if (lookups_pending > 0) { lookups_pending--; return Lookup::PENDING; }
    auto it = hosts.find(to);
    if (it == hosts.end()) return Lookup::FAILED;
    o = it->second; return Lookup::FOUND;
  }
  void forget(const char *) override { forgotten++; }
  Status received(uint32_t, const Message &m) override {
    if (answer != Status::OK) return answer;
    Got g{m.from, m.name, "", m.value};
    if (m.value.type == ValType::STRING) g.text.assign(m.value.s, m.value.slen);
    got.push_back(g); return Status::OK;
  }
  void fast(uint32_t from, const Message &m) override { fasts.push_back({from, m.value.i}); }
  void quick(uint32_t to, int32_t val) {
    Value v; v.type = ValType::INT; v.i = val;
    uint8_t p[PAYLOAD_MAX]; e->sendFast(to, p, encodePayload(p, "gw", "f", v), g_now);
  }
  void finished(uint16_t i, Result r, uint32_t) override { CHECK(!results.count(i)); results[i] = r; }
  bool post(uint16_t i, const char *to, int32_t val) {
    Value v; v.type = ValType::INT; v.i = val;
    uint8_t p[PAYLOAD_MAX]; size_t n = encodePayload(p, "gw", "n", v);
    Outgoing *o = Engine::make(i, to, p, n);
    if (e->submit(o)) return true;
    free(o); return false;
  }
};

static void run(Net &net, std::vector<Gw *> gws, uint32_t ms) {
  for (uint32_t t = 0; t < ms; t += 10, g_now += 10) {
    std::vector<Packet> due;
    for (size_t k = 0; k < net.air.size();) {
      if ((int32_t)(g_now - net.air[k].at) >= 0) { due.push_back(net.air[k]); net.air.erase(net.air.begin() + k); }
      else k++;
    }
    std::shuffle(due.begin(), due.end(), g_rng);
    for (auto &p : due) for (auto *g : gws) if (g->ip == p.to) g->e->onPacket(p.from, p.d.data(), p.d.size(), g_now);
    for (auto *g : gws) g->e->loop(g_now);
  }
}

static void payloads() {
  uint8_t b[PAYLOAD_MAX]; Message m;
  Value v; v.type = ValType::FLOAT; v.f = 21.5f;
  size_t n = encodePayload(b, "gateway_abc", "boiler", v);
  CHECK(n && decodePayload(b, n, m) && m.value.f == 21.5f && !strcmp(m.from, "gateway_abc") && !strcmp(m.name, "boiler"));
  for (size_t k = 0; k < n; k++) CHECK(!decodePayload(b, k, m));
  std::string big(STR_MAX, 'x');
  v.type = ValType::STRING; v.s = big.data(); v.slen = STR_MAX;
  std::string name(NAME_MAX_LEN, 'n');
  n = encodePayload(b, "gateway_abc", name.c_str(), v);
  CHECK(n == PAYLOAD_MAX && decodePayload(b, n, m) && m.value.slen == STR_MAX && !memcmp(m.value.s, big.data(), STR_MAX));
  v.slen = STR_MAX + 1; CHECK(!encodePayload(b, "a", "b", v));
  v.slen = 0; n = encodePayload(b, "", "b", v); CHECK(n && decodePayload(b, n, m) && m.value.slen == 0);
  CHECK(!encodePayload(b, "a", "", v));
  for (int k = 0; k < 200000; k++) {
    uint8_t r[64]; size_t l = g_rng() % 65; for (size_t j = 0; j < l; j++) r[j] = g_rng() % 6;
    std::vector<uint8_t> x(r, r + l); decodePayload(x.data(), l, m);
  }
}

static void basics() {
  Net net; Gw a(net, 1, 7), b(net, 2, 7), c(net, 3, 9);
  for (auto *g : {&a, &b, &c}) g->hosts = {{"a", 1}, {"b", 2}, {"b2", 2}, {"c", 3}, {"dead", 9}};
  CHECK(a.post(1, "b", 10) && a.post(2, "b", 11)); run(net, {&a, &b, &c}, 500);
  CHECK(b.got.size() == 2 && b.got[0].v.i == 10 && b.got[1].v.i == 11);
  CHECK(a.results[1] == Result::OK && a.results[2] == Result::OK);
  CHECK(net.log.size() == 6);                   // one CHALLENGE, then 2 packets each
  // both ways at the same time
  CHECK(a.post(3, "b", 1) && b.post(1, "a", 2)); run(net, {&a, &b}, 500);
  CHECK(b.got.size() == 3 && a.got.size() == 1 && b.results[1] == Result::OK);
  // other key
  a.post(4, "c", 1); run(net, {&a, &b, &c}, 6000);
  CHECK(a.results[4] == Result::TIMEOUT && c.got.empty() && c.e->stats().bad == 5 && a.forgotten == 1);
  // no such name, nobody listens, busy for a while, busy for good
  a.post(5, "nope", 1); run(net, {&a, &b}, 100); CHECK(a.results[5] == Result::NO_HOST);
  b.answer = Status::NOBODY; a.post(6, "b", 1); run(net, {&a, &b}, 300); CHECK(a.results[6] == Result::NOBODY);
  b.answer = Status::BUSY; a.post(7, "b", 77); run(net, {&a, &b}, 300); CHECK(!a.results.count(7));
  b.answer = Status::OK; run(net, {&a, &b}, 1500); CHECK(a.results[7] == Result::OK && b.got.back().v.i == 77);
  b.answer = Status::BUSY; a.post(8, "b", 1); run(net, {&a, &b}, 6000); CHECK(a.results[8] == Result::BUSY);
  b.answer = Status::OK;
  // a dead gateway does not hold up another one, the queue has a limit
  size_t had = b.got.size();
  for (int k = 0; k < MAX_OUT; k++) CHECK(a.post(20 + k, k % 2 ? "b" : "dead", k));
  CHECK(!a.post(40, "b", 1));
  run(net, {&a, &b}, 400); CHECK(b.got.size() == had + MAX_OUT / 2);
  run(net, {&a, &b}, 6000 * MAX_OUT / 2); CHECK(a.e->pending() == 0 && a.results[20] == Result::TIMEOUT);
  // two names of one gateway keep the order
  had = b.got.size(); a.post(50, "b", 1); a.post(51, "b2", 2); a.post(52, "b", 3); run(net, {&a, &b}, 500);
  CHECK(b.got.size() == had + 3 && b.got[had].v.i == 1 && b.got[had + 2].v.i == 3);
  // slow name lookup
  a.lookups_pending = 50; a.post(53, "b", 9); run(net, {&a, &b}, 1000); CHECK(a.results[53] == Result::OK);
  // restarts of either side
  b.restart(); a.post(54, "b", 5); run(net, {&a, &b}, 500); CHECK(a.results[54] == Result::OK);
  a.restart(); a.post(55, "b", 6); run(net, {&a, &b}, 500); CHECK(a.results[55] == Result::OK && b.got.back().v.i == 6);
  // given up on clear()
  a.post(56, "dead", 1); a.e->clear(); CHECK(a.results[56] == Result::TIMEOUT && a.e->pending() == 0);
  // a message to the gateway itself
  a.post(57, "a", 4); run(net, {&a, &b}, 500); CHECK(a.results[57] == Result::OK && a.got.back().v.i == 4);
}

static void attacks() {
  Net net; Gw a(net, 1, 7), b(net, 2, 7), c(net, 3, 7);
  a.hosts = b.hosts = c.hosts = {{"a", 1}, {"b", 2}, {"c", 3}};
  for (int k = 0; k < 20; k++) { a.post(100 + k, "b", k); run(net, {&a, &b}, 100); }
  CHECK(b.got.size() == 20);
  auto rec = net.log;
  // everything again to every gateway, before and after a restart
  for (int round = 0; round < 3; round++) {
    size_t na = a.got.size(), nb = b.got.size(), ra = a.results.size();
    for (auto &p : rec) for (auto *g : {&a, &b, &c}) g->e->onPacket(p.from, p.d.data(), p.d.size(), g_now);
    run(net, {&a, &b, &c}, 300);
    CHECK(a.got.size() == na && b.got.size() == nb && c.got.empty() && a.results.size() == ra);
    if (round == 0) b.restart(); else a.restart();
  }
  a.post(200, "b", 1); run(net, {&a, &b}, 500); CHECK(a.results[200] == Result::OK && b.got.size() == 21);
  // any changed byte, any cut
  Packet good; for (auto &p : rec) if (p.d[3] == DATA) good = p;
  uint32_t bad0 = b.e->stats().bad; size_t nb = b.got.size();
  for (size_t k = 2; k < good.d.size(); k++) { auto d = good.d; d[k] ^= 1 << (g_rng() % 8); b.e->onPacket(1, d.data(), d.size(), g_now); }
  CHECK(b.e->stats().bad == bad0 + good.d.size() - 2);
  for (size_t k = 0; k <= good.d.size() + 1; k++) { auto d = good.d; d.resize(k); if (k != good.d.size()) b.e->onPacket(1, d.data(), d.size(), g_now); }
  for (int k = 0; k < 100000; k++) { std::vector<uint8_t> d(g_rng() % 260); for (auto &x : d) x = (uint8_t)g_rng(); if (d.size() > 40) { d[0] = 'Z'; d[1] = 'L'; d[2] = 1; } b.e->onPacket(1, d.data(), d.size(), g_now); }
  CHECK(b.got.size() == nb);
}

// FAST: only the newest matters
static void fast() {
  Net net; net.delay = 0; Gw a(net, 1, 7), b(net, 2, 7), c(net, 3, 9);
  a.hosts = b.hosts = {{"a", 1}, {"b", 2}};
  a.quick(2, 1); run(net, {&a, &b}, 50);
  CHECK(b.fasts.size() == 1 && net.log.size() == 3);   // FAST, CHALLENGE, the same again
  for (int k = 2; k <= 50; k++) { a.quick(2, k); b.quick(1, k); run(net, {&a, &b}, 20); }
  CHECK(b.fasts.size() == 50 && a.fasts.size() == 49 && net.log.size() == 3 + 49 + 49 + 2);
  // the messages with an answer have their own session and counter
  size_t n = net.log.size();
  CHECK(a.post(1, "b", 5)); run(net, {&a, &b}, 100);
  CHECK(a.results[1] == Result::OK && net.log.size() == n + 4 && b.got.size() == 1);
  a.quick(2, 51); run(net, {&a, &b}, 50); CHECK(net.log.size() == n + 5 && b.fasts.back().second == 51);
  // restarts: at most the first one is repeated
  b.restart(); a.quick(2, 52); run(net, {&a, &b}, 50); CHECK(b.fasts.back().second == 52);
  a.restart(); a.quick(2, 53); run(net, {&a, &b}, 50); CHECK(b.fasts.back().second == 53);
  CHECK(b.fasts.size() == 53);
  // everything again, before and after restarts; another key
  run(net, {&a, &b}, 1100);
  auto rec = net.log; size_t na = a.fasts.size();
  for (int round = 0; round < 3; round++) {
    for (auto &p : rec) for (auto *g : {&a, &b, &c}) g->e->onPacket(p.from, p.d.data(), p.d.size(), g_now);
    run(net, {&a, &b, &c}, 100);
    CHECK(a.fasts.size() == na && b.fasts.size() == 53 && c.fasts.empty());
    if (round == 0) b.restart(); else a.restart();
  }
  a.quick(2, 54); run(net, {&a, &b}, 50); CHECK(b.fasts.size() == 54 && b.fasts.back().second == 54);
  // answers slower than the packets, lost, repeated and disordered ones
  Net bad; bad.loss = 25; bad.dup = 25; bad.delay = 250; Gw x(bad, 1, 7), y(bad, 2, 7);
  for (int k = 0; k < 3000; k++) {
    if (k % 500 == 250) y.restart();
    x.quick(2, k); run(bad, {&x, &y}, 100);
  }
  int back = 0; for (size_t k = 1; k < y.fasts.size(); k++) back += y.fasts[k].second <= y.fasts[k - 1].second;
  printf("fast, bad network: %d of 3000 arrived, %d out of order\n", (int)y.fasts.size(), back);
  CHECK(back == 0 && y.fasts.size() > 1200);
}

// Bad network: every message at most once (while the receiver remembers all
// its senders) and in order; delivered whenever the sender was told so
static void soak(int n, int max_twice, bool with_fast = false) {
  Net net; net.loss = 25; net.dup = 25; net.delay = 350;
  std::vector<std::unique_ptr<Gw>> own; std::vector<Gw *> gws;
  std::map<std::string, uint32_t> hosts;
  for (int k = 0; k < n; k++) { own.emplace_back(new Gw(net, 10 + k, 7)); gws.push_back(own.back().get()); hosts["g" + std::to_string(k)] = 10 + k; }
  for (auto *g : gws) g->hosts = hosts;
  int next = 0; std::map<int, std::pair<int, uint16_t>> sent;  // value -> sender, id
  for (int r = 0; r < 1500; r++) {
    int s = g_rng() % n, d = (g_rng() % 3) ? 0 : g_rng() % n;   // mostly to one
    uint16_t id = (uint16_t)(r + 1);
    if (gws[s]->post(id, ("g" + std::to_string(d)).c_str(), next)) { sent[next] = {s, id}; next++; }
    if (with_fast) for (int k = 0; k < 3; k++) { gws[s]->quick(10 + d, r); gws[d]->quick(10 + s, r); run(net, gws, 50); }
    else run(net, gws, 150);
  }
  net.loss = 0; run(net, gws, 40000);
  std::map<int, int> seen; int ok = 0, lost = 0, twice = 0, disorder = 0;
  for (auto *g : gws) { std::map<int, int> last; for (auto &x : g->got) { seen[x.v.i]++; int s = sent[x.v.i].first; if (last.count(s) && last[s] > x.v.i) disorder++; last[s] = x.v.i; } }
  for (auto &kv : sent) {
    Gw *g = gws[kv.second.first]; CHECK(g->results.count(kv.second.second));
    bool o = g->results[kv.second.second] == Result::OK; ok += o;
    if (o && !seen[kv.first]) lost++;
    if (seen[kv.first] > 1) twice++;
  }
  printf("soak, %d gateways: %d messages, %d confirmed, %d told ok but lost, %d twice, %d out of order\n", n, next, ok, lost, twice, disorder);
  CHECK(lost == 0); CHECK(twice <= max_twice); CHECK(disorder == 0); CHECK(ok > next * 8 / 10);
}

int main() {
  payloads(); basics(); attacks(); fast();
  soak(PEERS, 0); soak(PEERS, 0);
  soak(PEERS, 0, true);
  soak(PEERS + 4, 10);   // a forgotten sender may be served twice
  printf("%d checks, %d failed\n", g_checks, g_fail);
  return g_fail != 0;
}
