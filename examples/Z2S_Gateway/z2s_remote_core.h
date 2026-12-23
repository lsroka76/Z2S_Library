#pragma once

// Channels of other gateways: remote relays and resent temperature/humidity.
// Decides what is sent when; the outside world is behind Port, so that
// tools/link_host_test can run it on a PC.
//
// - One slot per local channel keeps only the newest value. It is repeated
//   until the other gateway has it: after 30 s, later every 60 s.
// - Relays: two remote relays that point at each other keep the same state.
//   Every change has a revision: the time of the change (seconds), always
//   above the last one known. The higher revision wins on both sides; equal
//   ones (switched at the same moment): the gateway with the lower MAC.
// - After a restart a relay asks the other gateway for its state.
// - A gateway that doesn't answer on the link gets the old TCP command. If
//   that works, TCP is used for the next 10 minutes.
//
// Not thread safe: everything is called from loop().

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "z2s_link_core.h"

namespace z2s_remote {

using z2s_link::Result;
using z2s_link::Status;

constexpr size_t   CMD_LEN      = 16;
constexpr size_t   TO_LEN       = 16;               // address or mDNS name + 0
constexpr uint32_t RETRY_MS     = 30000;            // the first 3 times
constexpr uint32_t RETRY_SLOW_MS = 60000;
constexpr uint32_t NO_ROOM_MS   = 200;
constexpr uint32_t MERGE_MS     = 50;               // temperature + humidity
constexpr uint32_t TCP_ONLY_MS  = 10UL * 60UL * 1000UL;
constexpr uint8_t  QUERY_ROUNDS = 10;
constexpr uint8_t  PEERS        = 8;
constexpr uint8_t  COMMAND_ID   = 0x80;             // low byte of a message id

enum class Kind : uint8_t { RELAY = 1, TH = 2, QUERY = 3 };
constexpr uint8_t HAS_TEMP = 1, HAS_HUMI = 2;

struct Command {
  Kind     kind;
  uint8_t  dst;             // channel of the receiving gateway
  uint8_t  src;             // channel of the sending gateway
  uint8_t  flags = 0;       // TH: HAS_TEMP, HAS_HUMI
  int32_t  a = 0;           // relay state / temperature x 100
  int32_t  b = 0;           // humidity x 100
  uint32_t rev = 0;         // relay: revision of the state
};

inline void encode(uint8_t out[CMD_LEN], const Command &c) {
  out[0] = (uint8_t)c.kind;
  out[1] = c.dst;
  out[2] = c.src;
  out[3] = c.flags;
  z2s_link::put32(out + 4, (uint32_t)c.a);
  z2s_link::put32(out + 8, (uint32_t)c.b);
  z2s_link::put32(out + 12, c.rev);
}

inline bool decode(const uint8_t *in, size_t len, Command &c) {
  if (len != CMD_LEN || in[0] < 1 || in[0] > 3) return false;
  c.kind  = (Kind)in[0];
  c.dst   = in[1];
  c.src   = in[2];
  c.flags = in[3];
  c.a     = (int32_t)z2s_link::get32(in + 4);
  c.b     = (int32_t)z2s_link::get32(in + 8);
  c.rev   = z2s_link::get32(in + 12);
  return true;
}

class Port {
 public:
  enum class Tcp : uint8_t { PENDING, OK, FAILED };
  enum class Link : uint8_t { OFF, WAIT, READY };   // no key, no socket yet

  virtual ~Port() = default;
  virtual Link link() = 0;
  // Queues a command on the link; false = no room
  virtual bool submit(const char *to, const uint8_t *data, size_t len, uint16_t id) = 0;
  // Old command (one text line), one at a time. Must not wait.
  virtual bool tcpStart(const char *to, const char *line) = 0;
  virtual Tcp  tcpPoll() = 0;
  // Unix time, 0 = not known yet
  virtual uint32_t clock() = 0;
  // Remote relay channels of this gateway; false = no such channel
  virtual bool relayGet(uint8_t ch, bool *on) = 0;
  virtual void relaySet(uint8_t ch, bool on) = 0;
  // New value for channel 'dst'; false = no channel that takes it
  virtual bool thSet(uint32_t ip, const Command &c) = 0;
  virtual void log(const char *to, uint8_t src, uint8_t dst, const char *text) = 0;
};

class Channels {
 public:
  Channels(Port &port, const uint8_t id[6]) : _port(port) { memcpy(_id, id, 6); }
  ~Channels() {
    while (_slots) { Slot *s = _slots; _slots = s->next; free(s); }
  }
  Channels(const Channels &) = delete;
  Channels &operator=(const Channels &) = delete;

  // The relay 'src' is switched here. It changes when the other gateway has
  // confirmed (relaySet()).
  void relay(uint8_t src, const char *to, uint8_t dst, bool on, uint32_t now) {
    Slot *s = slotFor(true, src);
    if (!s) return;
    target(*s, to, dst);
    s->a       = on;
    s->flags   = 1;
    s->query   = false;
    s->rev     = newRevision(s->rev);
    s->rounds  = 0;
    s->next_ms = now;
  }

  // The relay 'src' was changed by an old TCP command
  void relayChanged(uint8_t src) {
    Slot *s = slotFor(true, src);
    if (!s) return;
    drop(*s);
    s->rev = newRevision(s->rev);
  }

  // Asks for the state of the other relay, after a restart
  void query(uint8_t src, const char *to, uint8_t dst, uint32_t now) {
    Slot *s = slotFor(true, src);
    if (!s || s->flags || s->rev) return;      // switched or answered already
    target(*s, to, dst);
    s->query   = true;
    s->rounds  = 0;
    s->next_ms = now;
  }

  void temperature(uint8_t src, const char *to, uint8_t dst, int32_t v, uint32_t now) {
    th(src, to, dst, HAS_TEMP, v, now);
  }
  void humidity(uint8_t src, const char *to, uint8_t dst, int32_t v, uint32_t now) {
    th(src, to, dst, HAS_HUMI, v, now);
  }

  void loop(uint32_t now) {
    if (_tcp) {
      const Port::Tcp r = _port.tcpPoll();
      if (r != Port::Tcp::PENDING) tcpDone(r == Port::Tcp::OK, now);
    }
    for (Slot *s = _slots; s; s = s->next) {
      if (s->sending || !s->to[0] || !(s->flags || s->query) ||
          (int32_t)(now - s->next_ms) < 0)
        continue;
      Peer &p = peerFor(s->to);
      if (p.tcp && now - p.tcp_ms >= TCP_ONLY_MS) p.tcp = false;
      const Port::Link l = _port.link();
      if (l == Port::Link::OFF) drop(*s);        // the key was removed
      else if (p.tcp || s->use_tcp) startTcp(*s, now);
      else if (l == Port::Link::READY) startLink(*s, now);
    }
  }

  // A command from the link
  Status received(uint32_t ip, const uint8_t sender[6], const uint8_t *data,
                  size_t len, uint32_t *extra) {
    Command c;
    if (!decode(data, len, c)) return Status::BAD;
    if (c.kind == Kind::TH)
      return _port.thSet(ip, c) ? Status::OK : Status::NO_CHANNEL;

    bool on = false;
    if (!_port.relayGet(c.dst, &on)) return Status::NO_CHANNEL;
    Slot *s = slotFor(true, c.dst);
    if (!s) return Status::BUSY;
    const bool lower = memcmp(_id, sender, 6) < 0;

    if (c.kind == Kind::QUERY) {
      // both restarted: the lower MAC keeps its state. Switched here, but not
      // confirmed yet: the command is on its way.
      if (pending(*s) || (s->query && !lower)) return Status::NO_STATE;
      *extra = s->rev;
      return on ? Status::STATE_ON : Status::STATE_OFF;
    }

    const bool want = c.a != 0;
    if (c.rev < s->rev || (c.rev == s->rev && s->rev && want != wanted(*s, on) && lower)) {
      *extra = s->rev;
      return Status::KEPT;
    }
    drop(*s);
    s->rev = c.rev;
    _port.relaySet(c.dst, want);
    return Status::OK;
  }

  // Result of a command given to Port::submit()
  void finished(uint16_t id, Result r, uint32_t extra, uint32_t now) {
    Flight &f = _flights[id & (z2s_link::MAX_COMMANDS - 1)];
    if (!f.slot || f.id != id) return;
    Slot &s = *f.slot;
    f.slot = nullptr;
    s.sending = false;
    if (s.dropped) {                           // overtaken meanwhile
      s.dropped = false;
      s.sent = 0;
      return;
    }
    if (r == Result::TIMEOUT || r == Result::NO_HOST || r == Result::BUSY) {
      failed(s, r, now);
      return;
    }
    peerFor(s.to).link = true;
    if (s.sent_query) { answered(s, r, extra, now); return; }

    if (r == Result::OK) { confirmed(s, now); return; }
    s.sent = 0;
    if (r == Result::KEPT) {
      if (s.flags) { s.next_ms = now; return; }
      if (s.rev < CLOCK_VALID && extra >= CLOCK_VALID) {   // no clock here yet
        s.rev     = extra + 1;
        s.flags   = 1;
        s.next_ms = now;
        return;
      }
      _port.log(s.to, s.src, s.dst, "the state there is newer");
      s.query   = true;                        // take it over
      s.rounds  = 0;
      s.next_ms = now;
      return;
    }
    _port.log(s.to, s.src, s.dst, z2s_link::resultText(r));
    s.rounds  = 0;
    s.next_ms = now;                           // for a newer value
  }

 private:
  static constexpr uint32_t CLOCK_VALID = 1600000000;

  struct Slot {
    Slot    *next;
    uint32_t next_ms, rev;
    int32_t  a, b;
    char     to[TO_LEN];
    uint8_t  src, dst;
    uint8_t  flags;         // values not sent yet (relay: 1)
    uint8_t  sent;          // values on their way
    uint8_t  rounds;        // failed so far
    bool     is_relay;
    bool     query;         // ask for the state
    bool     sending;       // link or TCP
    bool     sent_query;
    bool     dropped;       // ignore the result
    bool     sent_on;
    bool     use_tcp;       // no answer on the link: try the old command
  };
  struct Flight { Slot *slot = nullptr; uint16_t id = 0; };
  struct Peer {
    char     to[TO_LEN] = {};
    bool     link = false;  // has answered on the link
    bool     tcp = false;   // only knows TCP
    uint32_t tcp_ms = 0;
    uint32_t used = 0;
  };

  Slot *slotFor(bool is_relay, uint8_t src) {
    for (Slot *s = _slots; s; s = s->next)
      if (s->is_relay == is_relay && s->src == src) return s;
    auto *s = static_cast<Slot *>(calloc(1, sizeof(Slot)));
    if (!s) return nullptr;
    s->is_relay = is_relay;
    s->src  = src;
    s->next = _slots;
    _slots  = s;
    return s;
  }

  Peer &peerFor(const char *to) {
    Peer *old = &_peers[0];
    for (auto &p : _peers) {
      if (strcmp(p.to, to) == 0) { p.used = ++_tick; return p; }
      if (p.used < old->used) old = &p;
    }
    *old = Peer();
    snprintf(old->to, sizeof(old->to), "%s", to);
    old->used = ++_tick;
    return *old;
  }

  uint32_t newRevision(uint32_t last) const {
    const uint32_t c = _port.clock();
    return c > last ? c : last + 1;
  }

  // Another destination: what is known about the old one is void
  void target(Slot &s, const char *to, uint8_t dst) {
    if (s.dst == dst && strcmp(s.to, to) == 0) return;
    drop(s);
    s.rev = 0;
    s.dst = dst;
    snprintf(s.to, sizeof(s.to), "%s", to);
  }

  static void drop(Slot &s) {
    s.flags = 0;
    s.query = false;
    s.use_tcp = false;
    if (s.sending) s.dropped = true;
  }

  // Switched here and not confirmed yet
  static bool pending(const Slot &s) { return s.flags || (s.sent && !s.dropped); }

  // State this relay has or is about to have
  static bool wanted(const Slot &s, bool on) {
    return pending(s) ? s.a != 0 : on;
  }

  void th(uint8_t src, const char *to, uint8_t dst, uint8_t flag, int32_t v, uint32_t now) {
    Slot *s = slotFor(false, src);
    if (!s) return;
    target(*s, to, dst);
    if (flag == HAS_TEMP) s->a = v; else s->b = v;
    // a gateway that doesn't answer is tried again at its time
    if (!s->flags && !s->sending && !s->rounds) s->next_ms = now + MERGE_MS;
    s->flags |= flag;
  }

  void startLink(Slot &s, uint32_t now) {
    Flight *f = nullptr;
    uint8_t k = 0;
    for (uint8_t j = 0; j < z2s_link::MAX_COMMANDS; j++) {
      if (!_flights[j].slot) { f = &_flights[j]; k = j; }
      else if (strcmp(_flights[j].slot->to, s.to) == 0) return;   // one at a time
    }
    if (!f) return;
    Command c;
    c.kind  = !s.is_relay ? Kind::TH : s.flags ? Kind::RELAY : Kind::QUERY;
    c.dst   = s.dst;
    c.src   = s.src;
    c.flags = s.is_relay ? 0 : s.flags;
    c.a     = s.a;
    c.b     = s.b;
    c.rev   = s.rev;
    uint8_t data[CMD_LEN];
    encode(data, c);
    _seq++;
    const uint16_t id = (uint16_t)((_seq << 8) | COMMAND_ID | k);
    if (!_port.submit(s.to, data, sizeof(data), id)) {
      s.next_ms = now + NO_ROOM_MS;
      return;
    }
    f->slot = &s;
    f->id   = id;
    sent(s);
    s.sent_query = c.kind == Kind::QUERY;
  }

  static void sent(Slot &s) {
    s.sending = true;
    s.dropped = false;
    s.sent    = s.flags;
    s.flags   = 0;
    s.sent_on = s.a != 0;
    s.sent_query = false;
  }

  void confirmed(Slot &s, uint32_t now) {
    s.sent    = 0;
    s.rounds  = 0;
    s.next_ms = now + (s.is_relay ? 0 : MERGE_MS);
    if (s.is_relay && !s.flags) _port.relaySet(s.src, s.sent_on);
  }

  void answered(Slot &s, Result r, uint32_t extra, uint32_t now) {
    s.sent_query = false;
    if (s.flags) { s.next_ms = now; return; }  // switched here meanwhile
    s.query = false;
    if ((r == Result::STATE_ON || r == Result::STATE_OFF) && extra >= s.rev) {
      s.rev = extra;
      const bool on = r == Result::STATE_ON;
      bool is = !on;
      if (_port.relayGet(s.src, &is) && is != on) _port.relaySet(s.src, on);
    } else if (r == Result::NO_CHANNEL) {
      _port.log(s.to, s.src, s.dst, z2s_link::resultText(r));
    }
  }

  // No answer on the link: an older gateway? One that has answered before is
  // more likely switched off.
  void failed(Slot &s, Result r, uint32_t now) {
    const Peer &p = peerFor(s.to);
    if (putBack(s, now)) return;
    if (!s.sent_query && (!p.link || s.rounds >= 3) && r != Result::NO_HOST) {
      s.use_tcp = true;
      s.next_ms = now;
      return;
    }
    again(s, r == Result::NO_HOST ? z2s_link::resultText(r) : "no answer", now);
  }

  // Values on their way are waiting again, unless there is a newer one. True:
  // the relay was switched again meanwhile, send that at once.
  static bool putBack(Slot &s, uint32_t now) {
    const bool newer = s.is_relay && s.flags;
    s.flags |= s.sent;
    s.sent = 0;
    if (newer) s.next_ms = now;
    return newer;
  }

  void again(Slot &s, const char *why, uint32_t now) {
    if (s.rounds < 255) s.rounds++;
    if (s.rounds == 1) _port.log(s.to, s.src, s.dst, why);
    s.next_ms = now + (s.rounds <= 3 ? RETRY_MS : RETRY_SLOW_MS);
    if (s.query && s.rounds >= QUERY_ROUNDS) s.query = false;
    for (Slot *o = _slots; o; o = o->next)     // the same gateway: no need to ask
      if (o != &s && !o->is_relay && !o->sending && strcmp(o->to, s.to) == 0 &&
          (int32_t)(o->next_ms - s.next_ms) < 0) {
        o->next_ms = s.next_ms;
        if (!o->rounds) o->rounds = 1;
      }
  }

  void startTcp(Slot &s, uint32_t now) {
    if (!s.flags) { s.query = false; return; }   // old firmware can't be asked
    if (_tcp) return;                          // busy: next loop
    s.use_tcp = false;
    char line[32];
    if (s.is_relay) {
      snprintf(line, sizeof(line), "Z2SCMD%02u%03u%08ld\n", s.a ? 1u : 0u, s.dst, 0L);
    } else {
      const bool t = s.flags & HAS_TEMP;       // one value each
      snprintf(line, sizeof(line), "Z2SCMD%02u%03u%03u%08ld\n", t ? 16u : 17u, s.dst,
               s.src, (long)(t ? s.a : s.b));
    }
    if (!_port.tcpStart(s.to, line)) { again(s, "no connection", now); return; }
    const uint8_t all = s.flags;
    sent(s);
    if (!s.is_relay) {
      s.sent  = (all & HAS_TEMP) ? HAS_TEMP : HAS_HUMI;
      s.flags = all & (uint8_t)~s.sent;
    }
    _tcp = &s;
  }

  void tcpDone(bool ok, uint32_t now) {
    Slot &s = *_tcp;
    _tcp = nullptr;
    s.sending = false;
    Peer &p = peerFor(s.to);
    if (ok && !p.tcp) p.tcp_ms = now;          // not renewed: updated meanwhile?
    p.tcp = ok;
    if (ok) p.link = false;
    if (s.dropped) { s.dropped = false; s.sent = 0; return; }
    if (ok) { confirmed(s, now); return; }
    if (!putBack(s, now)) again(s, "no answer", now);
  }

  Port    &_port;
  uint8_t  _id[6];
  Slot    *_slots = nullptr;
  Slot    *_tcp = nullptr;                     // uses the TCP client
  Flight   _flights[z2s_link::MAX_COMMANDS];
  Peer     _peers[PEERS];
  uint32_t _tick = 0;
  uint8_t  _seq = 0;
};

}  // namespace z2s_remote
