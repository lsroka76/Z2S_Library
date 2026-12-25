// Channels on the display of another gateway (z2s_share_core.h) over the real
// link engine, on a network that loses, repeats and delays packets.
#include <cstdio>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "z2s_share_core.h"

using namespace z2s_share;
namespace ln = z2s_link;

static int g_bad = 0;
#define CHECK(x) do { if (!(x)) { printf("FAILED %s:%d %s\n", __FILE__, __LINE__, #x); g_bad++; } } while (0)

static std::mt19937 g_rng(5);
static uint32_t g_now = 1000;

struct Packet { uint32_t due, from, to; std::vector<uint8_t> d; };
struct Net { std::vector<Packet> air; int loss = 0, repeat = 0; uint32_t delay = 5; size_t count = 0; };

struct Gw : ln::Port, SourcePort, ViewerPort {
  Net &net;
  uint32_t ip;
  bool on = true, old = false;
  std::unique_ptr<ln::Engine> link;
  std::unique_ptr<Source> source;
  std::unique_ptr<Viewer> viewer;
  // our channels
  std::map<int, TftChSnap> ch;
  std::map<int, std::string> names;
  // what the display knows
  std::map<int, Record> shown[MAX_GATEWAYS];
  std::map<int, std::string> shown_name[MAX_GATEWAYS];
  Contact contacts[MAX_GATEWAYS] = {};
  std::vector<std::string> items;
  int list_done = -1;

  Gw(Net &n, uint32_t i) : net(n), ip(i) { boot(); }
  void boot() {
    uint8_t id[6] = {1, 2, 3, 4, 5, (uint8_t)ip};
    viewer.reset(new Viewer(*this));
    source.reset(new Source(*this));
    link.reset(new ln::Engine(*this, id));
  }
  // link
  void send(uint32_t to, const uint8_t *d, size_t n) override {
    net.count++;
    for (int k = 0; k < 1 + ((int)(g_rng() % 100) < net.repeat); k++)
      if ((int)(g_rng() % 100) >= net.loss)
        net.air.push_back({g_now + 1 + (uint32_t)(g_rng() % net.delay), ip, to, {d, d + n}});
  }
  void random(uint8_t *o, size_t n) override { while (n--) *o++ = (uint8_t)g_rng(); }
  bool mac(const uint8_t *d, size_t n, uint8_t out[ln::MAC_LEN]) override {
    uint32_t h = 99;
    for (size_t k = 0; k < n; k++) h = (h ^ d[k]) * 16777619u;
    for (size_t k = 0; k < ln::MAC_LEN; k++) out[k] = (uint8_t)(h >> (k % 4 * 8));
    return true;
  }
  Lookup resolve(const char *to, uint32_t &o) override {
    if (!strcmp(to, "nobody")) return Lookup::FAILED;
    o = (uint32_t)atoi(to);
    return Lookup::FOUND;
  }
  void forget(const char *) override {}
  Status received(uint32_t, const ln::Message &) override { return Status::NOBODY; }
  Status command(uint32_t from, const uint8_t *, const uint8_t *d, size_t n, uint32_t *) override {
    if (old || !isShare(d, n)) return Status::BAD;
    return d[0] == STATE || d[0] == LIST_PART ? viewer->received(d, n, g_now)
                                              : source->received(from, d, n, g_now);
  }
  void finished(uint16_t id, Result r, uint32_t) override {
    if (id & ID_VIEWER) viewer->finished(id, r, g_now); else source->finished(id, r, g_now);
  }
  bool queue(const char *to, const uint8_t *d, size_t n, uint16_t id) {
    ln::Outgoing *o = ln::Engine::make(id, to, d, n, ln::COMMAND);
    if (o && link->submit(o)) return true;
    free(o);
    return false;
  }
  // source
  bool send(uint32_t to, const uint8_t *d, size_t n, uint16_t id) override {
    return queue(std::to_string(to).c_str(), d, n, id);
  }
  bool read(uint8_t c, TftChSnap &o) override {
    auto it = ch.find(c);
    if (it == ch.end()) return false;
    o = it->second;
    return true;
  }
  void name(uint8_t c, char *o, size_t cap) override { snprintf(o, cap, "%s", names[c].c_str()); }
  uint16_t count() override { return (uint16_t)ch.size(); }
  uint8_t list(uint16_t first, uint8_t *o, uint8_t max) override {
    uint8_t n = 0;
    uint16_t pos = 0;
    for (auto &c : ch) if (pos++ >= first && n < max) o[n++] = (uint8_t)c.first;
    return n;
  }
  // viewer
  bool send(const char *to, const uint8_t *d, size_t n, uint16_t id) override { return queue(to, d, n, id); }
  uint16_t random() override { return (uint16_t)g_rng(); }
  void state(uint8_t g, const Record &r) override {
    shown[g][r.snap.ch] = r;
    if (r.has_name) shown_name[g][r.snap.ch] = r.name;
  }
  void contact(uint8_t g, Contact c) override { contacts[g] = c; }
  void listItem(uint8_t, uint8_t c, uint8_t k, const char *n) override {
    items.push_back(std::to_string(c) + "/" + std::to_string(k) + "/" + n);
  }
  void listDone(uint8_t, bool ok) override { list_done = ok; }
};

static void run(Net &net, std::vector<Gw *> gws, uint32_t ms) {
  for (const uint32_t end = g_now + ms; g_now < end; g_now += 10) {
    auto air = std::move(net.air);
    net.air.clear();
    for (auto &p : air) {
      if (p.due > g_now) { net.air.push_back(p); continue; }
      for (auto *g : gws) if (g->on && g->ip == p.to) g->link->onPacket(p.from, p.d.data(), p.d.size(), g_now);
    }
    for (auto *g : gws) if (g->on) { g->link->loop(g_now); g->source->loop(g_now); g->viewer->loop(g_now); }
  }
}

static TftChSnap channel(int c, int seed) {
  std::mt19937 r((unsigned)(c * 1000 + seed));
  TftChSnap s;
  s.ch = (uint8_t)c;
  s.kind = (uint8_t)(1 + r() % 15);
  s.style = (uint8_t)(r() % 7);
  s.online = r() % 2; s.on = r() % 2; s.readonly = r() % 2;
  s.battery = (uint8_t)r();
  s.rssi = (int8_t)r();
  s.v_valid = (uint8_t)(r() % 16);
  for (int i = 0; i < 4; i++) if (s.has((uint8_t)i)) s.v[i] = (float)(r() % 100000) / 100 - 300;
  if (s.kind == TFT_CK_HVAC) {
    s.hvac_mode = (uint8_t)(r() % 8); s.hvac_heating = r() % 2; s.hvac_cooling = r() % 2; s.hvac_schedule = r() % 2;
    s.hvac_min = (int16_t)r(); s.hvac_max = (int16_t)r();
  } else if (s.kind == TFT_CK_GPM) {
    s.precision = (uint8_t)(r() % 5);
    strcpy(s.unit_before, "~"); strcpy(s.unit_after, "123456789012345");
  }
  return s;
}

static bool same(const TftChSnap &a, const TftChSnap &b) {
  uint8_t x[RECORD_MAX], y[RECORD_MAX];
  TftChSnap c = a, d = b;
  c.rssi = d.rssi = 0;
  const size_t n = encodeRecord(x, c, nullptr);
  return n == encodeRecord(y, d, nullptr) && !memcmp(x, y, n);
}

static bool allSame(Gw &display, uint8_t g, Gw &other, int n) {
  int ok = 0;
  for (int c = 0; c < n; c++) {
    const TftChSnap s = other.ch.count(c) ? other.ch[c] : TftChSnap();
    if (!display.shown[g].count(c)) continue;
    TftChSnap t = display.shown[g][c].snap;
    if (!other.ch.count(c)) t.ch = 0xFF;
    ok += same(s, t) && display.shown_name[g][c] == other.names[c];
  }
  return ok == n;
}

static void records() {
  std::string longest(TFT_NAME_LEN - 1, 'n');
  for (int c = 0; c < 2000; c++) {
    const TftChSnap s = channel(c % 250, c);
    uint8_t b[RECORD_MAX];
    const size_t n = encodeRecord(b, s, c % 2 ? longest.c_str() : nullptr);
    CHECK(n <= RECORD_MAX && n + 4 <= ln::PAYLOAD_MAX);
    Record r;
    Reader q(b, b + n);
    CHECK(decodeRecord(q, r) && q.p == q.end && same(s, r.snap) && r.snap.rssi == s.rssi);
    CHECK(r.has_name == (c % 2 == 1) && (!r.has_name || longest == r.name));
    for (size_t k = 0; k < n; k++) { Reader z(b, b + k); CHECK(!decodeRecord(z, r)); }
  }
  // garbage does no harm
  Net net; Gw a(net, 1);
  a.viewer->watch(0, "2", (const uint8_t *)"\1\2\3", 3, g_now);
  for (int k = 0; k < 300000; k++) {
    std::vector<uint8_t> x(g_rng() % 60);
    for (auto &v : x) v = (uint8_t)(g_rng() % 9);
    if (x.size() > 1) { x[0] = (uint8_t)(4 + g_rng() % 4); x[1] = 1; }
    if (!isShare(x.data(), x.size())) continue;
    if (x[0] == STATE || x[0] == LIST_PART) a.viewer->received(x.data(), x.size(), g_now);
    else a.source->received(9, x.data(), x.size(), g_now);
    Record r; Reader q(x.data(), x.data() + x.size()); while (decodeRecord(q, r) && q.p < q.end) {}
  }
}

static void network(int loss, int repeat, uint32_t delay, uint32_t seed) {
  g_rng.seed(seed);
  Net net; net.loss = loss; net.repeat = repeat; net.delay = delay;
  Gw a(net, 1), b(net, 2), c(net, 3);
  const int N = 40;
  uint8_t want[N];
  for (int k = 0; k < N; k++) {
    want[k] = (uint8_t)k;
    if (k == 7) continue;                                  // doesn't exist
    b.ch[k] = channel(k, 1); b.names[k] = "Kanał " + std::to_string(k);
    c.ch[k] = channel(k, 2); c.names[k] = std::string(39, (char)('a' + k % 20));
  }
  const uint32_t settle = loss ? 60000 : 5000;
  a.viewer->watch(0, "2", want, N, g_now);
  a.viewer->watch(1, "3", want, N, g_now);
  run(net, {&a, &b, &c}, settle);
  CHECK(allSame(a, 0, b, N) && allSame(a, 1, c, N));
  if (!loss) CHECK(a.contacts[0] == Contact::OK && a.contacts[1] == Contact::OK && a.contacts[2] == Contact::NONE);
  // changes, also fast ones: the last state always arrives
  for (int k = 0; k < 200; k++) {
    const int ch = (int)(g_rng() % N);
    if (ch != 7) b.ch[ch] = channel(ch, 100 + k);
    run(net, {&a, &b, &c}, 50);
  }
  b.ch.erase(9); b.names[9] = "";                          // deleted
  run(net, {&a, &b, &c}, settle);
  CHECK(a.shown[0][9].snap.kind == TFT_CK_NONE);
  a.shown_name[0][9] = "";
  CHECK(allSame(a, 0, b, N) && allSame(a, 1, c, N));
  // only the signal strength changes: silence
  if (!loss) {
    const size_t before = net.count;
    for (int k = 0; k < 200; k++) { b.ch[1].rssi = (int8_t)k; run(net, {&a, &b, &c}, 100); }
    CHECK(net.count - before <= 4);
  }
  // list for the editor, while states are on their way
  a.viewer->list(1, g_now);
  run(net, {&a, &b, &c}, 12500);
  if (!loss || a.list_done == 1) {
    CHECK(a.list_done == 1 && a.items.size() == c.ch.size());
    size_t k = 0;
    for (auto &x : c.ch) {
      if (k < a.items.size())
        CHECK(a.items[k] == std::to_string(x.first) + "/" + std::to_string(x.second.kind) + "/" + c.names[x.first]);
      k++;
    }
  }
  // each of them restarts
  a.boot(); a.shown[0].clear(); a.shown[1].clear();
  a.viewer->watch(0, "2", want, N, g_now); a.viewer->watch(1, "3", want, N, g_now);
  b.boot(); b.ch[3] = channel(3, 999);
  run(net, {&a, &b, &c}, 40000 + settle);
  a.shown_name[0][9] = "";
  CHECK(allSame(a, 0, b, N) && allSame(a, 1, c, N));
  // nothing shown any more
  a.viewer->watch(0, "2", want, 0, g_now);
  run(net, {&a, &b, &c}, settle * 2);
  CHECK(b.source->watchers() == 0 && c.source->watchers() == 1);
}

static void trouble() {
  g_rng.seed(3);
  Net net; Gw a(net, 1), b(net, 2), c(net, 3), d(net, 4);
  const uint8_t want[3] = {1, 2, 3};
  for (int k = 1; k < 4; k++) { b.ch[k] = channel(k, 1); b.names[k] = "x"; }
  // off, wrong name, old firmware
  b.on = false; c.old = true;
  a.viewer->watch(0, "2", want, 3, g_now);
  a.viewer->watch(1, "nobody", want, 3, g_now);
  a.viewer->watch(2, "3", want, 3, g_now);
  run(net, {&a, &b, &c}, 20000);
  CHECK(a.contacts[0] == Contact::NO_ANSWER && a.contacts[1] == Contact::NO_HOST && a.contacts[2] == Contact::OLD_FIRMWARE);
  b.on = true;
  run(net, {&a, &b, &c}, 40000);
  CHECK(a.contacts[0] == Contact::OK && a.shown[0].size() == 3);
  // the display goes away: the watch ends
  a.on = false; b.ch[1] = channel(1, 5);
  run(net, {&a, &b, &c}, LEASE_MS + 1000);
  CHECK(b.source->watchers() == 0);
  a.on = true;
  run(net, {&a, &b, &c}, 60000);
  CHECK(a.contacts[0] == Contact::OK && same(a.shown[0][1].snap, b.ch[1]));
  // twice in the list, by name and by address
  a.viewer->watch(3, "02", want, 2, g_now);
  run(net, {&a, &b, &c}, 3000);
  CHECK(b.source->watchers() == 2 && a.shown[3].size() == 2);
  a.viewer->watch(3, "02", want, 0, g_now);
  run(net, {&a, &b, &c}, 3000);
  CHECK(b.source->watchers() == 1);
  // a second display fits, a third one doesn't
  Gw e(net, 5);
  d.viewer->watch(0, "2", want, 3, g_now);
  run(net, {&a, &b, &c, &d, &e}, 3000);
  e.viewer->watch(0, "2", want, 3, g_now);
  run(net, {&a, &b, &c, &d, &e}, 30000);
  CHECK(d.contacts[0] == Contact::OK && e.contacts[0] == Contact::BUSY && a.contacts[0] == Contact::OK);
}

int main() {
  records();
  network(0, 0, 5, 1);
  for (uint32_t s = 1; s <= 6; s++) network(10 * (int)(s % 4), 10, 5 + 40 * (s % 3), s);
  trouble();
  printf(g_bad ? "%d checks FAILED\n" : "ok\n", g_bad);
  printf("Source %zu B, Viewer %zu B, record max %zu B\n", sizeof(Source), sizeof(Viewer), RECORD_MAX);
  return g_bad != 0;
}
