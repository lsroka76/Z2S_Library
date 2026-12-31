#include "z2s_link.h"

#include <Arduino.h>
#include <Preferences.h>
#include <errno.h>
#include <esp_mac.h>
#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <lwip/sockets.h>
#include <mdns.h>
#if defined(CONFIG_IDF_TARGET_ESP32S3)
#include <esp_wifi.h>
#endif

#include <Z2S_log.h>
#include <supla/network/network.h>
#include <bssl/bearssl_hash.h>
#include <bssl/bearssl_hmac.h>

extern char GatewayMDNSLocalName[12];          // z2s_devices_table.cpp

using namespace z2s_link;

namespace {

constexpr const char *NVS_NS  = "z2s_link";
constexpr const char *NVS_KEY = "key";

constexpr uint16_t KEY_ROUNDS         = 2000;    // slows down guessing a key
constexpr uint8_t  MAX_PACKETS_PER_LOOP = 8;
constexpr uint32_t OPEN_RETRY_MS      = 5000;
constexpr uint8_t  NAMES              = 4;       // remembered mDNS names
constexpr uint32_t NAME_TTL_MS        = 10UL * 60UL * 1000UL;
constexpr uint32_t LOOKUP_MS          = 2000;
constexpr uint8_t  FAST_SLOTS         = 4;       // different names on their way
constexpr uint32_t FAST_MAX_AGE_MS    = 2500;    // longer than a lookup
constexpr uint32_t FAST_NO_HOST_MS    = 5000;    // no new lookup of a missing name
constexpr uint32_t FAST_AWAKE_MS      = 10000;

// "name.local" -> length of "name"
size_t bareNameLen(const char *to) {
  size_t n = strlen(to);
  if (n > 6 && strcasecmp(to + n - 6, ".local") == 0) n -= 6;
  return n;
}

// mDNS names of other gateways. Allocated with the first key and kept: a
// running lookup can't be cancelled.
class Names {
 public:
  Port::Lookup resolve(const char *to, uint32_t &ip) {
    in_addr a;
    if (inet_pton(AF_INET, to, &a) == 1) {
      ip = a.s_addr;
      return Port::Lookup::FOUND;
    }
    const size_t n = bareNameLen(to);
    pollSearch();
    const uint32_t now = millis();
    for (auto &e : _names) {
      if (!e.used || !same(e, to, n)) continue;
      if (_search && &e == _searching) return Port::Lookup::PENDING;
      if (e.ip && now - e.ms < NAME_TTL_MS) {
        ip = e.ip;
        return Port::Lookup::FOUND;
      }
      if (e.failed) {            // tell it once, look again for the next message
        e.used = false;
        return Port::Lookup::FAILED;
      }
      if (_search) return Port::Lookup::PENDING;   // one lookup at a time
      return startSearch(e) ? Port::Lookup::PENDING : Port::Lookup::FAILED;
    }
    if (_search) return Port::Lookup::PENDING;       // one lookup at a time
    Name *e = &_names[0];
    for (auto &x : _names) {
      if (!x.used) { e = &x; break; }
      if (now - x.ms > now - e->ms) e = &x;
    }
    *e = Name();
    memcpy(e->name, to, n);
    e->used = true;
    return startSearch(*e) ? Port::Lookup::PENDING : Port::Lookup::FAILED;
  }

  void forget(const char *to) {
    const size_t n = bareNameLen(to);
    for (auto &e : _names)
      if (e.used && same(e, to, n) && !(_search && &e == _searching)) e.used = false;
  }

 private:
  struct Name {
    char     name[TO_MAX + 1] = {};
    bool     used = false;
    bool     failed = false;
    uint32_t ip = 0;
    uint32_t ms = 0;
  };

  static bool same(const Name &e, const char *to, size_t n) {
    return strlen(e.name) == n && strncasecmp(e.name, to, n) == 0;
  }

  bool startSearch(Name &e) {
    e.ip = 0;
    e.failed = false;
    e.ms = millis();
    _search = mdns_query_async_new(e.name, nullptr, nullptr, MDNS_TYPE_A,
                                   LOOKUP_MS, 1, nullptr);
    _searching = &e;
    if (!_search) e.used = false;              // mDNS is not running
    return _search != nullptr;
  }

  void pollSearch() {
    if (!_search) return;
    mdns_result_t *r = nullptr;
    if (!mdns_query_async_get_results(_search, 0, &r, nullptr)) return;
    for (mdns_ip_addr_t *a = r ? r->addr : nullptr; a; a = a->next) {
      if (a->addr.type == ESP_IPADDR_TYPE_V4) {
        _searching->ip = a->addr.u_addr.ip4.addr;
        break;
      }
    }
    mdns_query_results_free(r);
    mdns_query_async_delete(_search);
    _search = nullptr;
    _searching->ms = millis();
    _searching->failed = (_searching->ip == 0);
    if (_searching->failed)
      log_w("gateway link: %s.local not found", _searching->name);
  }

  Name                _names[NAMES];
  mdns_search_once_t *_search = nullptr;
  Name               *_searching = nullptr;
};
Names *s_names = nullptr;

class LinkPort : public Port {
 public:
  ~LinkPort() override {
    if (_sock >= 0) close(_sock);
  }

  bool open() {
    _sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (_sock < 0) {
      log_e("gateway link: no socket (%d)", errno);
      return false;
    }
    sockaddr_in a = {};
    a.sin_family      = AF_INET;
    a.sin_port        = htons(Z2S_LINK_PORT);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(_sock, (sockaddr *)&a, sizeof(a)) != 0) {
      log_e("gateway link: UDP port %u not available (%d)", Z2S_LINK_PORT, errno);
      return false;
    }
    return true;
  }

  void setKey(const uint8_t key[KEY_LEN]) {
    br_hmac_key_init(&_key, &br_sha256_vtable, key, KEY_LEN);
  }

  // One packet, 0 = none
  size_t receive(uint8_t *buf, size_t cap, uint32_t &ip) {
    sockaddr_in a = {};
    socklen_t al = sizeof(a);
    int n = recvfrom(_sock, buf, cap, MSG_DONTWAIT, (sockaddr *)&a, &al);
    if (n <= 0 || a.sin_port != htons(Z2S_LINK_PORT)) return 0;
    ip = a.sin_addr.s_addr;
    return (size_t)n;
  }

  void send(uint32_t ip, const uint8_t *data, size_t len) override {
    sockaddr_in a = {};
    a.sin_family      = AF_INET;
    a.sin_port        = htons(Z2S_LINK_PORT);
    a.sin_addr.s_addr = ip;
    if (sendto(_sock, data, len, MSG_DONTWAIT, (sockaddr *)&a, sizeof(a)) < 0)
      log_d("gateway link: send failed (%d)", errno);   // the retry decides
  }

  void random(uint8_t *out, size_t len) override { esp_fill_random(out, len); }

  bool mac(const uint8_t *data, size_t len, uint8_t out[MAC_LEN]) override {
    br_hmac_context c;
    br_hmac_init(&c, &_key, 0);
    br_hmac_update(&c, data, len);
    br_hmac_out(&c, out);
    return true;
  }

  Lookup resolve(const char *to, uint32_t &ip) override {
    return s_names->resolve(to, ip);
  }
  void forget(const char *to) override { s_names->forget(to); }

 private:
  int                 _sock = -1;
  br_hmac_key_context _key;
};

portMUX_TYPE      s_mux = portMUX_INITIALIZER_UNLOCKED;
Z2S_LinkHandlers  s_handlers = {};
Z2S_LinkCommandHandlers s_command = {};
bool              s_enabled = false;
volatile bool     s_has_key = false;
volatile bool     s_key_changed = false;
uint8_t           s_key[KEY_LEN] = {};      // loop() only
Outgoing         *s_inbox[MAX_PENDING] = {};   // from other tasks, s_mux
uint8_t           s_inbox_count = 0;           // s_mux
uint8_t           s_waiting = 0;               // inbox + engine, s_mux
uint32_t          s_open_ms = 0;
uint32_t          s_fast_ms = 0;               // last FAST packet in or out, loop()

// A FAST message on its way from Lua to loop()
struct FastOut {
  uint32_t ms;
  char     to[TO_MAX + 1];
  char     name[NAME_MAX_LEN + 1];
  uint8_t  len;
  uint8_t  payload[1];      // len bytes
};
FastOut          *s_fast[FAST_SLOTS] = {};     // s_mux
char              s_fast_no_host[TO_MAX + 1] = {};   // s_mux
uint32_t          s_fast_no_host_ms = 0;       // s_mux
Z2S_LinkStatus    s_status = {};               // s_mux

// Port with the handlers of the gateway
class CallbackPort : public LinkPort {
 public:
  Status received(uint32_t ip, const Message &m) override {
    return s_handlers.received ? s_handlers.received(ip, m) : Status::NOBODY;
  }
  Status command(uint32_t ip, const uint8_t sender[6], const uint8_t *data,
                 size_t len, uint32_t *extra) override {
    return s_command.received(ip, sender, data, len, extra);
  }
  void fast(uint32_t ip, const Message &m) override {
    s_fast_ms = millis() | 1;
    if (s_handlers.fast) s_handlers.fast(ip, m);
  }
  void finished(uint16_t id, Result r, uint32_t extra) override {
    if (id & 0x80) { s_command.finished(id, r, extra); return; }
    taskENTER_CRITICAL(&s_mux);
    if (s_waiting) s_waiting--;
    taskEXIT_CRITICAL(&s_mux);
    if (r != Result::OK) log_w("gateway link: message not delivered: %s", resultText(r));
    if (s_handlers.finished) s_handlers.finished(id, r);
  }
};

// Everything the running link needs, only allocated with a key
struct Running {
  CallbackPort port;
  Engine       engine;
  explicit Running(const uint8_t id[6]) : engine(port, id) {}
};
Running *s_run = nullptr;                      // loop() only

void deriveKey(const char *text) {
  br_sha256_context c;
  br_sha256_init(&c);
  br_sha256_update(&c, "z2s-link-1", 10);
  br_sha256_update(&c, text, strlen(text));
  br_sha256_out(&c, s_key);
  for (uint16_t k = 0; k < KEY_ROUNDS; k++) {
    br_sha256_init(&c);
    br_sha256_update(&c, s_key, KEY_LEN);
    br_sha256_update(&c, text, strlen(text));
    br_sha256_out(&c, s_key);
  }
}

bool loadKey() {
  char text[Z2S_LINK_KEY_MAX + 1] = {};
  Preferences prefs;
  if (prefs.begin(NVS_NS, /*readOnly=*/true)) {
    prefs.getString(NVS_KEY, text, sizeof(text));
    prefs.end();
  }
  const bool ok = strlen(text) >= Z2S_LINK_KEY_MIN;
  if (ok) deriveKey(text);
  memset(text, 0, sizeof(text));
  return ok;
}

// Messages that can't be sent any more
void failAll() {
  Outgoing *list[MAX_PENDING];
  taskENTER_CRITICAL(&s_mux);
  const uint8_t n = s_inbox_count;
  memcpy(list, s_inbox, sizeof(list));
  s_inbox_count = 0;
  s_waiting = (s_waiting > n) ? s_waiting - n : 0;
  taskEXIT_CRITICAL(&s_mux);
  for (uint8_t k = 0; k < n; k++) {
    if (s_handlers.finished) s_handlers.finished(list[k]->id, Result::TIMEOUT);
    free(list[k]);
  }
}

void dropFast() {
  FastOut *old[FAST_SLOTS];
  taskENTER_CRITICAL(&s_mux);
  memcpy(old, s_fast, sizeof(old));
  memset(s_fast, 0, sizeof(s_fast));
  s_fast_no_host[0] = '\0';
  taskEXIT_CRITICAL(&s_mux);
  for (auto *f : old) free(f);
}

void sendFastMessages() {
  for (auto &slot : s_fast) {
    char to[TO_MAX + 1];
    taskENTER_CRITICAL(&s_mux);
    const bool     used = slot != nullptr;
    const uint32_t ms   = used ? slot->ms : 0;
    if (used) strcpy(to, slot->to);
    taskEXIT_CRITICAL(&s_mux);
    if (!used) continue;

    uint32_t ip = 0;
    Port::Lookup l = Port::Lookup::FAILED;
    const bool old = millis() - ms > FAST_MAX_AGE_MS;     // the network was down
    if (!old) l = s_run->port.resolve(to, ip);
    if (l == Port::Lookup::PENDING) continue;             // a newer one may replace it

    // only this function empties a slot, and a slot keeps its 'to'
    taskENTER_CRITICAL(&s_mux);
    FastOut *f = slot;
    slot = nullptr;
    if (l == Port::Lookup::FAILED && !old) {
      strcpy(s_fast_no_host, to);
      s_fast_no_host_ms = millis();
    }
    taskEXIT_CRITICAL(&s_mux);
    if (l == Port::Lookup::FOUND) {
      s_run->engine.sendFast(ip, f->payload, f->len, millis());
      s_fast_ms = millis() | 1;
    }
    free(f);
  }
}

// With modem sleep the access point holds packets for a sleeping station until
// a beacon, 100 ms and more. The S3 stays awake while FAST messages are in use.
// Not on the C6: it shares its radio with Zigbee.
void keepWifiAwake() {
#if defined(CONFIG_IDF_TARGET_ESP32S3)
  static bool           s_awake = false;
  static wifi_ps_type_t s_before = WIFI_PS_MIN_MODEM;
  static uint32_t       s_check_ms = 0;
  const uint32_t now = millis();
  const bool want = s_fast_ms && now - s_fast_ms < FAST_AWAKE_MS;
  if (!want) s_fast_ms = 0;
  if (want == s_awake && (!want || now - s_check_ms < 5000)) return;
  s_check_ms = now;
  wifi_ps_type_t ps;
  if (esp_wifi_get_ps(&ps) != ESP_OK) return;
  if (want) {                                  // again after a reconnect
    if (!s_awake) s_before = ps;
    if (ps != WIFI_PS_NONE && esp_wifi_set_ps(WIFI_PS_NONE) != ESP_OK) return;
  } else {
    esp_wifi_set_ps(s_before);
  }
  s_awake = want;
#endif
}

void stop() {
  if (s_run) s_run->engine.clear();
  delete s_run;
  s_run = nullptr;
  failAll();
  dropFast();
}

bool start() {
  const uint32_t now = millis();
  if (s_open_ms && now - s_open_ms < OPEN_RETRY_MS) return false;
  s_open_ms = now ? now : 1;
  if (!s_names) s_names = new (std::nothrow) Names();
  if (!s_names) return false;
  uint8_t mac[6] = {};
  esp_efuse_mac_get_default(mac);
  s_run = new (std::nothrow) Running(mac);
  if (!s_run) return false;
  if (!s_run->port.open()) {
    delete s_run;
    s_run = nullptr;
    return false;
  }
  s_run->port.setKey(s_key);
  log_i("gateway link: listening on UDP port %u", Z2S_LINK_PORT);
  return true;
}

}  // namespace

/*****************************************************************************/

void Z2S_linkSetHandlers(const Z2S_LinkHandlers &handlers) { s_handlers = handlers; }

void Z2S_linkBegin(const Z2S_LinkCommandHandlers &handlers) {
  s_command  = handlers;
  s_enabled  = true;
  s_has_key  = loadKey();
}

void Z2S_linkLoop() {
  if (!s_enabled) return;
  keepWifiAwake();

  if (s_key_changed) {
    s_key_changed = false;
    stop();                                    // sessions of the old key
    s_has_key = loadKey();
    s_open_ms = 0;
  }
  if (!s_has_key) {
    if (s_waiting) failAll();
    return;
  }
  if (!s_run && (!Supla::Network::IsReady() || !start())) return;

  // new messages from other tasks
  for (;;) {
    Outgoing *o = nullptr;
    taskENTER_CRITICAL(&s_mux);
    if (s_inbox_count) {
      o = s_inbox[0];
      s_inbox_count--;
      memmove(s_inbox, s_inbox + 1, s_inbox_count * sizeof(s_inbox[0]));
    }
    taskEXIT_CRITICAL(&s_mux);
    if (!o) break;
    s_run->engine.submit(o);   // fits: MAX_PENDING of the MAX_OUT places are ours
  }

  uint8_t buf[PACKET_MAX + 1];                 // + 1: longer ones are refused
  for (uint8_t k = 0; k < MAX_PACKETS_PER_LOOP; k++) {
    uint32_t ip = 0;
    const size_t n = s_run->port.receive(buf, sizeof(buf), ip);
    if (!n) break;
    s_run->engine.onPacket(ip, buf, n, millis());
  }
  s_run->engine.loop(millis());
  sendFastMessages();

  taskENTER_CRITICAL(&s_mux);
  s_status.stats = s_run->engine.stats();
  taskEXIT_CRITICAL(&s_mux);
}

bool Z2S_linkSend(const char *to, const char *name, const Value &value,
                  uint16_t id, const char **err) {
  *err = nullptr;
  if (!s_enabled || !s_has_key) { *err = "no link key"; return false; }

  uint8_t payload[PAYLOAD_MAX];
  const size_t n = encodePayload(payload, GatewayMDNSLocalName, name, value);
  if (!n) { *err = "message too long"; return false; }

  taskENTER_CRITICAL(&s_mux);
  const bool room = s_waiting < MAX_PENDING;
  if (room) s_waiting++;
  taskEXIT_CRITICAL(&s_mux);
  if (!room) { *err = "busy"; return false; }

  Outgoing *o = Engine::make(id, to, payload, n);
  taskENTER_CRITICAL(&s_mux);
  if (o && s_inbox_count < MAX_PENDING) {
    s_inbox[s_inbox_count++] = o;
  } else {
    if (s_waiting) s_waiting--;
    *err = o ? "busy" : "low memory";
  }
  taskEXIT_CRITICAL(&s_mux);
  if (*err) { free(o); return false; }
  return true;
}

bool Z2S_linkSendFast(const char *to, const char *name, const Value &value,
                      const char **err) {
  *err = nullptr;
  if (!s_enabled || !s_has_key) { *err = "no link key"; return false; }

  uint8_t payload[PAYLOAD_MAX];
  const size_t n = encodePayload(payload, GatewayMDNSLocalName, name, value);
  if (!n || strlen(to) > TO_MAX) { *err = "message too long"; return false; }
  auto *f = static_cast<FastOut *>(malloc(sizeof(FastOut) + n));
  if (!f) { *err = "low memory"; return false; }
  f->ms  = millis();
  f->len = (uint8_t)n;
  strcpy(f->to, to);
  strcpy(f->name, name);
  memcpy(f->payload, payload, n);

  FastOut *old = nullptr;
  FastOut **slot = nullptr;
  taskENTER_CRITICAL(&s_mux);
  if (strcmp(s_fast_no_host, to) == 0 && f->ms - s_fast_no_host_ms < FAST_NO_HOST_MS) {
    *err = "gateway name not found";
  } else {
    for (auto &x : s_fast) {
      if (!x) { if (!slot) slot = &x; continue; }
      if (strcmp(x->to, to) == 0 && strcmp(x->name, name) == 0) { slot = &x; break; }
    }
    if (slot) { old = *slot; *slot = f; }
    else *err = "busy";
  }
  taskEXIT_CRITICAL(&s_mux);
  free(old);
  if (*err) { free(f); return false; }
  return true;
}

bool Z2S_linkCommand(const char *to, const uint8_t *data, size_t len, uint16_t id) {
  if (!s_run) return false;
  Outgoing *o = Engine::make(id, to, data, len, COMMAND);
  if (o && s_run->engine.submit(o)) return true;
  free(o);
  return false;
}

void Z2S_linkCancel(uint16_t id) {
  if (s_run) s_run->engine.cancel(id);
}

Port::Lookup Z2S_linkResolve(const char *to, uint32_t &ip) {
  return s_names ? s_names->resolve(to, ip) : Port::Lookup::FAILED;
}

bool Z2S_linkIsOpen() { return s_run != nullptr; }

bool Z2S_linkHasKey() { return s_has_key; }

bool Z2S_linkSetKey(const char *key) {
  const size_t n = key ? strlen(key) : 0;
  if (n && (n < Z2S_LINK_KEY_MIN || n > Z2S_LINK_KEY_MAX)) return false;
  Preferences prefs;
  if (!prefs.begin(NVS_NS, /*readOnly=*/false)) return false;
  const bool ok = n ? prefs.putString(NVS_KEY, key) == n
                    : (!prefs.isKey(NVS_KEY) || prefs.remove(NVS_KEY));
  prefs.end();
  if (ok) {
    s_key_changed = true;                      // loop() takes it over
    log_i("gateway link: key %s", n ? "saved" : "removed");
  }
  return ok;
}

void Z2S_linkGetStatus(Z2S_LinkStatus &out) {
  taskENTER_CRITICAL(&s_mux);
  out = s_status;
  out.pending = s_waiting;
  taskEXIT_CRITICAL(&s_mux);
  out.has_key = s_has_key;
  out.open    = s_run != nullptr;
}
