#include "z2s_remote_link.h"

#include <Arduino.h>
#include <Preferences.h>
#include <errno.h>
#include <esp_mac.h>
#include <fcntl.h>
#include <freertos/FreeRTOS.h>
#include <lwip/sockets.h>
#include <new>
#include <time.h>

#include <Z2S_log.h>
#include <Z2S_remote_link.h>

#include "z2s_link.h"
#include "z2s_remote_core.h"
#include "z2s_share.h"

using namespace z2s_remote;

namespace {

constexpr const char *NVS_NS  = "z2s_link";
constexpr const char *NVS_TCP = "old_tcp";

constexpr uint16_t TCP_PORT       = 1234;
constexpr uint32_t TCP_TIMEOUT_MS = 2000;
constexpr uint32_t CLOCK_MIN      = 1700000000;   // Unix time is set
constexpr uint8_t  INBOX_MAX      = 32;

Z2S_RemoteHost s_host = {};
volatile bool  s_old_commands = true;

// Sends one line to port 1234 of an older gateway and reads its "OK"
class TcpClient {
 public:
  bool start(const char *to, const char *line) {
    snprintf(_to, sizeof(_to), "%s", to);
    snprintf(_line, sizeof(_line), "%s", line);
    _ms    = millis();
    _state = State::RESOLVE;
    _len   = 0;
    return true;
  }

  Port::Tcp poll() {
    if (_state != State::RESOLVE && millis() - _ms > TCP_TIMEOUT_MS)
      return done(false);
    switch (_state) {
      case State::RESOLVE: {
        uint32_t ip = 0;
        const auto l = Z2S_linkResolve(_to, ip);
        if (l == z2s_link::Port::Lookup::PENDING) return Port::Tcp::PENDING;
        if (l == z2s_link::Port::Lookup::FAILED || !connectTo(ip)) return done(false);
        _ms    = millis();
        _state = State::CONNECT;
      } return Port::Tcp::PENDING;

      case State::CONNECT: {
        fd_set w;
        FD_ZERO(&w);
        FD_SET(_sock, &w);
        timeval none = {};
        const int n = select(_sock + 1, nullptr, &w, nullptr, &none);
        if (n == 0) return Port::Tcp::PENDING;
        int err = 0;
        socklen_t l = sizeof(err);
        if (n < 0 || getsockopt(_sock, SOL_SOCKET, SO_ERROR, &err, &l) != 0 || err)
          return done(false);
        const int len = (int)strlen(_line);
        if (::send(_sock, _line, len, MSG_DONTWAIT) != len) return done(false);
        _state = State::REPLY;
      } return Port::Tcp::PENDING;

      default: {
        const int n = recv(_sock, _reply + _len, sizeof(_reply) - 1 - _len, MSG_DONTWAIT);
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return Port::Tcp::PENDING;
        if (n <= 0) return done(false);
        _len += (uint8_t)n;
        _reply[_len] = '\0';
        if (strncmp(_reply, "OK", 2) == 0) return done(true);
        if (_len >= 2) return done(false);
      } return Port::Tcp::PENDING;
    }
  }

  ~TcpClient() { shut(); }

 private:
  enum class State : uint8_t { RESOLVE, CONNECT, REPLY };

  bool connectTo(uint32_t ip) {
    _sock = socket(AF_INET, SOCK_STREAM, 0);
    if (_sock < 0) return false;
    fcntl(_sock, F_SETFL, fcntl(_sock, F_GETFL, 0) | O_NONBLOCK);
    sockaddr_in a = {};
    a.sin_family      = AF_INET;
    a.sin_port        = htons(TCP_PORT);
    a.sin_addr.s_addr = ip;
    return connect(_sock, (sockaddr *)&a, sizeof(a)) == 0 || errno == EINPROGRESS;
  }

  Port::Tcp done(bool ok) {
    shut();
    return ok ? Port::Tcp::OK : Port::Tcp::FAILED;
  }

  void shut() {
    if (_sock >= 0) close(_sock);
    _sock = -1;
  }

  int      _sock = -1;
  State    _state = State::RESOLVE;
  uint32_t _ms = 0;
  uint8_t  _len = 0;
  char     _to[TO_LEN];
  char     _line[32];
  char     _reply[8];
};

class HostPort : public Port {
 public:
  Link link() override {
    if (!Z2S_linkHasKey()) return Link::OFF;
    return Z2S_linkIsOpen() ? Link::READY : Link::WAIT;
  }
  bool submit(const char *to, const uint8_t *data, size_t len, uint16_t id) override {
    return Z2S_linkCommand(to, data, len, id);
  }
  bool tcpStart(const char *to, const char *line) override { return _tcp.start(to, line); }
  Tcp  tcpPoll() override { return _tcp.poll(); }
  uint32_t clock() override {
    const time_t t = time(nullptr);
    return t > (time_t)CLOCK_MIN ? (uint32_t)t : 0;
  }
  bool relayGet(uint8_t ch, bool *on) override { return s_host.relay_get(ch, on); }
  void relaySet(uint8_t ch, bool on) override { s_host.relay_set(ch, on); }
  bool thSet(uint32_t ip, const Command &c) override {
    bool ok = false;
    if (c.flags & HAS_TEMP) ok = s_host.th_set(c.dst, ip, c.src, false, c.a);
    if (c.flags & HAS_HUMI) ok = s_host.th_set(c.dst, ip, c.src, true, c.b) || ok;
    return ok;
  }
  void log(const char *to, uint8_t src, uint8_t dst, const char *text) override {
    log_w("remote channel: %u -> %s channel %u: %s", src, to, dst, text);
  }

 private:
  TcpClient _tcp;
};

struct Running {
  HostPort port;
  Channels channels;
  explicit Running(const uint8_t id[6]) : channels(port, id) {}
};
Running *s_run = nullptr;        // allocated with the first use, loop() only

// Calls of the channels, which may come from other tasks
enum class What : uint8_t { RELAY, QUERY, TEMPERATURE, HUMIDITY };
struct Request {
  Request *next;
  What     what;
  uint8_t  src, dst;
  int32_t  value;
  char     to[TO_LEN];
};
portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
Request     *s_first = nullptr, *s_last = nullptr;   // s_mux
uint8_t      s_requests = 0;                         // s_mux

bool request(What what, uint8_t src, const char *to, uint8_t dst, int32_t value) {
  auto *r = static_cast<Request *>(calloc(1, sizeof(Request)));
  if (!r) return false;
  r->what  = what;
  r->src   = src;
  r->dst   = dst;
  r->value = value;
  snprintf(r->to, sizeof(r->to), "%s", to);
  taskENTER_CRITICAL(&s_mux);
  const bool room = s_requests < INBOX_MAX;
  if (room) {
    if (s_last) s_last->next = r; else s_first = r;
    s_last = r;
    s_requests++;
  }
  taskEXIT_CRITICAL(&s_mux);
  if (!room) free(r);
  return room;
}

Request *nextRequest() {
  taskENTER_CRITICAL(&s_mux);
  Request *r = s_first;
  if (r) {
    s_first = r->next;
    if (!s_first) s_last = nullptr;
    s_requests--;
  }
  taskEXIT_CRITICAL(&s_mux);
  return r;
}

Channels *channels() {
  if (!s_run) {
    uint8_t mac[6] = {};
    esp_efuse_mac_get_default(mac);
    s_run = new (std::nothrow) Running(mac);
  }
  return s_run ? &s_run->channels : nullptr;
}

z2s_link::Status onCommand(uint32_t ip, const uint8_t sender[6], const uint8_t *data,
                           size_t len, uint32_t *extra) {
  if (Z2S_isShareCommand(data, len)) return Z2S_shareReceived(ip, data, len, extra);
  Channels *c = channels();
  return c ? c->received(ip, sender, data, len, extra) : z2s_link::Status::BUSY;
}

void onFinished(uint16_t id, z2s_link::Result r, uint32_t extra) {
  if (Z2S_isShareId(id)) { Z2S_shareFinished(id, r, extra); return; }
  if (s_run) s_run->channels.finished(id, r, extra, millis());
}

const Z2S_RemoteLink LINK = {
  Z2S_linkHasKey,
  [](uint8_t src, const char *to, uint8_t dst, bool on) {
    return request(What::RELAY, src, to, dst, on);
  },
  [](uint8_t src, const char *to, uint8_t dst) {
    return request(What::QUERY, src, to, dst, 0);
  },
  [](uint8_t src, const char *to, uint8_t dst, bool humidity, int32_t value) {
    return request(humidity ? What::HUMIDITY : What::TEMPERATURE, src, to, dst, value);
  },
};

}  // namespace

/*****************************************************************************/

void Z2S_remoteLinkBegin(const Z2S_RemoteHost &host) {
  s_host = host;
  Preferences prefs;
  if (prefs.begin(NVS_NS, /*readOnly=*/true)) {
    s_old_commands = prefs.getBool(NVS_TCP, true);
    prefs.end();
  }
  Z2S_shareBegin();
  Z2S_linkBegin({onCommand, onFinished});
  Z2S_remoteLink = &LINK;
}

void Z2S_remoteLinkLoop() {
  while (Request *r = nextRequest()) {
    if (Channels *c = channels()) {
      const uint32_t now = millis();
      switch (r->what) {
        case What::RELAY:       c->relay(r->src, r->to, r->dst, r->value != 0, now); break;
        case What::QUERY:       c->query(r->src, r->to, r->dst, now); break;
        case What::TEMPERATURE: c->temperature(r->src, r->to, r->dst, r->value, now); break;
        case What::HUMIDITY:    c->humidity(r->src, r->to, r->dst, r->value, now); break;
      }
    }
    free(r);
  }
  if (s_run) s_run->channels.loop(millis());
  Z2S_shareLoop();
}

void Z2S_remoteRelayChanged(uint8_t ch) {
  if (Z2S_linkHasKey() && s_run) s_run->channels.relayChanged(ch);
}

void Z2S_oldCommandsOffByDefault() {
  Preferences prefs;
  if (!prefs.begin(NVS_NS, /*readOnly=*/false)) return;
  if (!prefs.isKey(NVS_TCP)) prefs.putBool(NVS_TCP, false);
  prefs.end();
}

bool Z2S_oldCommandsAllowed() { return s_old_commands; }

bool Z2S_setOldCommandsAllowed(bool on) {
  Preferences prefs;
  if (!prefs.begin(NVS_NS, /*readOnly=*/false)) return false;
  const bool ok = prefs.putBool(NVS_TCP, on) == 1;
  prefs.end();
  if (ok) s_old_commands = on;
  return ok;
}
