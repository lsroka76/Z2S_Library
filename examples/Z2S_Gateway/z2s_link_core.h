#pragma once

// Gateway link: small signed messages between Z2S gateways over UDP.
// Protocol engine only - no Arduino, no sockets, no crypto library, so it
// also runs in the host test (tools/link_host_test). z2s_link.cpp connects
// it to lwIP, mDNS and mbedTLS.
//
// Packet (little endian): 38 B header, payload, 16 B tag.
//   0  'Z' 'L'   magic
//   2  u8        version (1)
//   3  u8        type: 1 = DATA, 2 = ACK, 3 = CHALLENGE, 4 = COMMAND,
//                   5 = FAST
//   4  6 B       sender id (base MAC)
//   10 8 B       mid: random, one per message; ACK and CHALLENGE repeat it
//   18 8 B       nonce: receiver's session number (DATA, CHALLENGE)
//   26 u32       counter (DATA, FAST: this message, CHALLENGE: last accepted;
//                ACK of a COMMAND: extra answer)
//   30 6 B       DATA: 0, ACK and CHALLENGE: id of the gateway it answers
//   36 u8        ACK: status, otherwise 0
//   37 u8        payload length (DATA), otherwise 0
//   tag          HMAC-SHA256(key, header + payload), first 16 B
//
// Replay protection: the receiver keeps a random nonce and the last counter
// for each sender. A DATA packet with another nonce or an old counter is not
// delivered; it is answered with a CHALLENGE that carries the valid ones and
// the sender sends the message again with them. The nonce is new after every
// restart, so recorded packets are worthless.
//
// A message is delivered once. It can come twice only when its ACK is lost
// and the receiver restarts, or hears from more than PEERS gateways, before
// the next try. Messages to one gateway keep their order: the next
// one is sent when the previous one is answered or given up.
//
// FAST is for values where only the newest one matters (z2s.send_fast): one
// packet, no ACK, no retry. It has a counter of its own, so it never disturbs
// the messages above. A packet older than the last accepted one is dropped.
// The first packet of a session is answered with a CHALLENGE too; the sender
// then repeats its newest one once. The mid is the same for all FAST packets of
// a session. Firmware up to 1.9.84 ignores them.
//
// Packets are signed, not encrypted.

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>

namespace z2s_link {

constexpr uint8_t  VERSION      = 1;
constexpr size_t   HEADER_LEN   = 38;
constexpr size_t   TAG_LEN      = 16;
constexpr size_t   MAC_LEN      = 32;
constexpr size_t   KEY_LEN      = 32;

constexpr size_t   FROM_MAX     = 11;   // gateway mDNS name
constexpr size_t   NAME_MAX_LEN = 31;   // message name
constexpr size_t   STR_MAX      = 128;  // string value
constexpr size_t   TO_MAX       = 32;   // destination: address or mDNS name
// from, name (each with a length byte), value type, string length, string
constexpr size_t   PAYLOAD_MAX  = 1 + FROM_MAX + 1 + NAME_MAX_LEN + 1 + 1 + STR_MAX;
constexpr size_t   PACKET_MAX   = HEADER_LEN + PAYLOAD_MAX + TAG_LEN;
static_assert(PAYLOAD_MAX <= 255, "payload length is one byte");

constexpr uint8_t  PEERS        = 8;    // remembered senders / destinations
constexpr uint8_t  MAX_PENDING  = 8;    // script messages waiting for an answer
constexpr uint8_t  MAX_COMMANDS = 4;    // channel commands waiting for one
constexpr uint8_t  MAX_SHARE    = 3;    // channels shown on another display, taps there
constexpr uint8_t  MAX_OUT      = MAX_PENDING + MAX_COMMANDS + MAX_SHARE;
constexpr uint8_t  MAX_TRIES    = 5;
constexpr uint8_t  MAX_CHALLENGES = 3;
constexpr uint16_t FAST_REPEAT_MS = 1000;   // a FAST message is too old to repeat then

// wait after try 1..5; ~5 s in all
constexpr uint16_t RETRY_MS[MAX_TRIES] = {200, 400, 800, 1600, 2000};

// COMMAND: like DATA, for the channels of the gateway (z2s_remote_core.h,
// z2s_share_core.h).
// Firmware 1.9.52 doesn't know it and doesn't answer.
enum Type : uint8_t { DATA = 1, ACK = 2, CHALLENGE = 3, COMMAND = 4, FAST = 5 };

// Answer of the receiving gateway (ACK status)
enum class Status : uint8_t {
  OK = 0,         // given to the receiver
  NOBODY = 1,     // nothing receives messages there
  BUSY = 2,       // queue full: the sender tries again
  BAD = 3,        // payload not understood
  // answers to a COMMAND
  NO_CHANNEL = 4, // no such channel there
  KEPT = 5,       // relay: the state there is newer
  STATE_OFF = 6,  // state query: relay state
  STATE_ON = 7,
  NO_STATE = 8,   // state query: keep your own state
};

enum class Result : uint8_t {
  OK, TIMEOUT, NOBODY, BUSY, BAD, NO_HOST,
  NO_CHANNEL, KEPT, STATE_OFF, STATE_ON, NO_STATE,
};

// The other gateway got it
inline bool delivered(Result r) { return r == Result::OK || r >= Result::KEPT; }

inline const char *resultText(Result r) {
  switch (r) {
    case Result::OK:      return "ok";
    case Result::NOBODY:  return "no script receives messages there";
    case Result::BUSY:    return "the other gateway is busy";
    case Result::BAD:     return "message refused by the other gateway";
    case Result::NO_HOST: return "gateway name not found";
    case Result::NO_CHANNEL: return "no such channel there";
    default:              return "no answer";
  }
}

enum class ValType : uint8_t { NIL = 0, BOOL = 1, INT = 2, FLOAT = 3, STRING = 4 };

struct Value {
  ValType type = ValType::NIL;
  union {
    bool    b;
    int32_t i;
    float   f;
    uint8_t slen;
  };
  const char *s = nullptr;   // STRING: not terminated
  Value() : i(0) {}
};

struct Message {
  char  from[FROM_MAX + 1];
  char  name[NAME_MAX_LEN + 1];
  Value value;
};

/*****************************************************************************/
// Bytes

inline void put32(uint8_t *p, uint32_t v) {
  for (int k = 0; k < 4; k++) p[k] = (uint8_t)(v >> (8 * k));
}
inline uint32_t get32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
         ((uint32_t)p[3] << 24);
}

// Same time for equal and different tags
inline bool sameTag(const uint8_t *a, const uint8_t *b) {
  uint8_t d = 0;
  for (size_t k = 0; k < TAG_LEN; k++) d |= (uint8_t)(a[k] ^ b[k]);
  return d == 0;
}

// Returns the payload length, 0 when something is too long
inline size_t encodePayload(uint8_t *out, const char *from, const char *name,
                            const Value &v) {
  const size_t fl = strlen(from), nl = strlen(name);
  if (fl > FROM_MAX || nl == 0 || nl > NAME_MAX_LEN) return 0;
  if (v.type == ValType::STRING && v.slen > STR_MAX) return 0;
  uint8_t *p = out;
  *p++ = (uint8_t)fl;
  memcpy(p, from, fl); p += fl;
  *p++ = (uint8_t)nl;
  memcpy(p, name, nl); p += nl;
  *p++ = (uint8_t)v.type;
  switch (v.type) {
    case ValType::NIL:    break;
    case ValType::BOOL:   *p++ = v.b ? 1 : 0; break;
    case ValType::INT:    put32(p, (uint32_t)v.i); p += 4; break;
    case ValType::FLOAT: {
      uint32_t bits;
      memcpy(&bits, &v.f, 4);
      put32(p, bits); p += 4;
    } break;
    case ValType::STRING:
      *p++ = v.slen;
      if (v.slen) memcpy(p, v.s, v.slen);
      p += v.slen;
      break;
  }
  return (size_t)(p - out);
}

// m.value.s points into 'in'
inline bool decodePayload(const uint8_t *in, size_t len, Message &m) {
  const uint8_t *p = in, *end = in + len;
  auto text = [&](char *dst, size_t max, bool may_be_empty) {
    if (p >= end) return false;
    const size_t n = *p++;
    if (n > max || n > (size_t)(end - p) || (n == 0 && !may_be_empty)) return false;
    if (memchr(p, 0, n)) return false;
    memcpy(dst, p, n);
    dst[n] = '\0';
    p += n;
    return true;
  };
  if (!text(m.from, FROM_MAX, true) || !text(m.name, NAME_MAX_LEN, false)) return false;
  if (p >= end) return false;
  const uint8_t t = *p++;
  const size_t left = (size_t)(end - p);
  m.value = Value();
  m.value.type = (ValType)t;
  switch ((ValType)t) {
    case ValType::NIL:
      return left == 0;
    case ValType::BOOL:
      if (left != 1) return false;
      m.value.b = p[0] != 0;
      return true;
    case ValType::INT:
      if (left != 4) return false;
      m.value.i = (int32_t)get32(p);
      return true;
    case ValType::FLOAT: {
      if (left != 4) return false;
      const uint32_t bits = get32(p);
      memcpy(&m.value.f, &bits, 4);
      return true;
    }
    case ValType::STRING:
      if (left < 1 || p[0] > STR_MAX || left != 1u + p[0]) return false;
      m.value.slen = p[0];
      m.value.s = (const char *)(p + 1);
      return true;
  }
  return false;
}

/*****************************************************************************/

// What the engine needs from the outside. Called from Engine::loop() and
// Engine::onPacket() only.
class Port {
 public:
  enum class Lookup : uint8_t { PENDING, FOUND, FAILED };

  virtual ~Port() = default;
  virtual void send(uint32_t ip, const uint8_t *data, size_t len) = 0;
  virtual void random(uint8_t *out, size_t len) = 0;
  // HMAC-SHA256 with the shared key; false = failed
  virtual bool mac(const uint8_t *data, size_t len, uint8_t out[MAC_LEN]) = 0;
  // Address of 'to'. Must not wait: PENDING = ask again.
  virtual Lookup resolve(const char *to, uint32_t &ip) = 0;
  // The address of 'to' did not answer: look the name up again next time
  virtual void forget(const char *to) = 0;
  // A new message; the returned status goes to the sender
  virtual Status received(uint32_t ip, const Message &m) = 0;
  // A new channel command of the gateway 'sender' (MAC). *extra goes back too.
  virtual Status command(uint32_t ip, const uint8_t sender[6], const uint8_t *data,
                         size_t len, uint32_t *extra) {
    (void)ip; (void)sender; (void)data; (void)len; (void)extra;
    return Status::BAD;
  }
  // A FAST message, newer than all before it from this gateway
  virtual void fast(uint32_t ip, const Message &m) { (void)ip; (void)m; }
  // Final result of a message given to Engine::submit(); extra: from command()
  virtual void finished(uint16_t id, Result r, uint32_t extra) = 0;
};

// One outgoing message, allocated with its payload
struct Outgoing {
  uint16_t id;
  uint8_t  tries;            // sent so far with the current address
  uint8_t  challenges;
  bool     resolved;
  bool     busy;             // last answer was BUSY
  uint8_t  type;             // DATA or COMMAND
  uint8_t  payload_len;
  char     to[TO_MAX + 1];
  uint32_t ip;
  uint32_t counter;
  uint32_t sent_ms;
  uint8_t  mid[8];
  uint8_t  payload[1];       // payload_len bytes
};

struct Stats {
  uint32_t sent, failed, received, bad;   // bad: wrong key or damaged
};

class Engine {
 public:
  Engine(Port &port, const uint8_t id[6]) : _port(port) { memcpy(_id, id, 6); }
  ~Engine() { for (auto *&o : _out) { free(o); o = nullptr; } }
  Engine(const Engine &) = delete;
  Engine &operator=(const Engine &) = delete;

  static Outgoing *make(uint16_t id, const char *to, const uint8_t *payload,
                        size_t payload_len, Type type = DATA) {
    if (payload_len == 0 || payload_len > PAYLOAD_MAX || strlen(to) > TO_MAX)
      return nullptr;
    auto *o = static_cast<Outgoing *>(calloc(1, sizeof(Outgoing) + payload_len));
    if (!o) return nullptr;
    o->id = id;
    o->type = type;
    strcpy(o->to, to);
    o->payload_len = (uint8_t)payload_len;
    memcpy(o->payload, payload, payload_len);
    return o;
  }

  // Takes 'o' over; false (still the caller's) when MAX_OUT are waiting
  bool submit(Outgoing *o) {
    if (_count >= MAX_OUT) return false;
    _port.random(o->mid, sizeof(o->mid));
    _out[_count++] = o;
    return true;
  }

  // One FAST packet, sent at once
  void sendFast(uint32_t ip, const uint8_t *payload, size_t len, uint32_t now) {
    if (len == 0 || len > PAYLOAD_MAX) return;
    Dest &d = destFor(ip);
    if (d.fast_counter == 0) _port.random(d.fast_mid, sizeof(d.fast_mid));
    _fast_ip  = ip;
    _fast_ms  = now;
    _fast_len = (uint8_t)len;
    memcpy(_fast, payload, len);
    transmitFast(d);
  }

  // Gives up all waiting messages
  void clear() {
    while (_count) finish(0, Result::TIMEOUT);
  }

  // Gives up one message, without finished(). A copy may have arrived already.
  bool cancel(uint16_t id) {
    for (uint8_t k = 0; k < _count; k++) {
      if (_out[k]->id != id) continue;
      free(_out[k]);
      for (uint8_t j = k; j + 1 < _count; j++) _out[j] = _out[j + 1];
      _out[--_count] = nullptr;
      _stats.failed++;
      return true;
    }
    return false;
  }

  uint8_t pending() const { return _count; }
  const Stats &stats() const { return _stats; }

  void loop(uint32_t now) {
    for (uint8_t k = 0; k < _count;) {
      Outgoing *o = _out[k];
      if (!firstFor(k)) { k++; continue; }
      if (!o->resolved) {
        uint32_t ip = 0;
        const Port::Lookup l = _port.resolve(o->to, ip);
        if (l == Port::Lookup::PENDING) { k++; continue; }
        if (l == Port::Lookup::FAILED) { finish(k, Result::NO_HOST); continue; }
        o->ip = ip;
        o->resolved = true;
        if (!firstFor(k)) { k++; continue; }   // same gateway by another name
      }
      if (o->tries == 0 || now - o->sent_ms >= RETRY_MS[o->tries - 1]) {
        if (o->tries >= MAX_TRIES) {
          _port.forget(o->to);
          finish(k, o->busy ? Result::BUSY : Result::TIMEOUT);
          continue;
        }
        transmit(*o, now);
      }
      k++;
    }
  }

  void onPacket(uint32_t ip, const uint8_t *data, size_t len, uint32_t now) {
    if (len < HEADER_LEN + TAG_LEN || len > PACKET_MAX || data[0] != 'Z' ||
        data[1] != 'L')
      return;                                  // not ours
    const size_t body = len - TAG_LEN;
    uint8_t mac[MAC_LEN];
    if (data[2] != VERSION || body != HEADER_LEN + data[37] ||
        !_port.mac(data, body, mac) || !sameTag(mac, data + body)) {
      _stats.bad++;
      return;
    }
    switch (data[3]) {
      case DATA:
      case COMMAND:   onData(ip, data, now); break;
      case FAST:      onFast(ip, data); break;
      case ACK:       onAck(ip, data); break;
      case CHALLENGE: onChallenge(ip, data, now); break;
      default:        break;
    }
  }

 private:
  // What we know about a gateway that sends to us
  struct Sender {
    bool     used = false;
    uint8_t  id[6] = {};
    uint8_t  nonce[8] = {};
    uint8_t  last_mid[8] = {};
    Status   last_status = Status::OK;
    uint32_t last_extra = 0;
    uint32_t last_counter = 0;
    uint32_t last_fast = 0;                    // counter of the last FAST
    uint32_t seen = 0;
  };
  // What we know about a gateway we send to
  struct Dest {
    uint32_t ip = 0;                           // 0 = free
    uint8_t  nonce[8] = {};
    uint32_t counter = 0;                      // last one used
    uint8_t  fast_nonce[8] = {};               // the same for FAST
    uint8_t  fast_mid[8] = {};
    uint32_t fast_counter = 0;
    uint32_t seen = 0;
  };

  // No earlier message is waiting for the same gateway
  bool firstFor(uint8_t k) const {
    const Outgoing *o = _out[k];
    for (uint8_t j = 0; j < k; j++) {
      if (strcmp(_out[j]->to, o->to) == 0) return false;
      if (o->resolved && _out[j]->resolved && _out[j]->ip == o->ip) return false;
    }
    return true;
  }

  void finish(uint8_t k, Result r, uint32_t extra = 0) {
    Outgoing *o = _out[k];
    for (uint8_t j = k; j + 1 < _count; j++) _out[j] = _out[j + 1];
    _out[--_count] = nullptr;
    if (delivered(r)) _stats.sent++; else _stats.failed++;
    const uint16_t id = o->id;
    free(o);
    _port.finished(id, r, extra);
  }

  Dest &destFor(uint32_t ip) {
    Dest *old = &_dests[0];
    for (auto &d : _dests) {
      if (d.ip == ip) { d.seen = ++_tick; return d; }
      if (d.seen < old->seen) old = &d;
    }
    *old = Dest();
    old->ip = ip;
    old->seen = ++_tick;
    return *old;
  }

  Sender &senderFor(const uint8_t *id) {
    Sender *old = &_senders[0];
    for (auto &s : _senders) {
      if (s.used && memcmp(s.id, id, 6) == 0) { s.seen = ++_tick; return s; }
      if (s.seen < old->seen) old = &s;
    }
    *old = Sender();
    old->used = true;
    memcpy(old->id, id, 6);
    _port.random(old->nonce, sizeof(old->nonce));
    old->seen = ++_tick;
    return *old;
  }

  void header(uint8_t *p, Type type, const uint8_t *mid) const {
    memset(p, 0, HEADER_LEN);
    p[0] = 'Z'; p[1] = 'L'; p[2] = VERSION; p[3] = type;
    memcpy(p + 4, _id, 6);
    memcpy(p + 10, mid, 8);
  }

  void signAndSend(uint32_t ip, uint8_t *p, size_t body) {
    uint8_t mac[MAC_LEN];
    if (!_port.mac(p, body, mac)) return;
    memcpy(p + body, mac, TAG_LEN);
    _port.send(ip, p, body + TAG_LEN);
  }

  void transmit(Outgoing &o, uint32_t now) {
    Dest &d = destFor(o.ip);
    if (o.tries == 0) o.counter = ++d.counter;
    o.tries++;
    o.sent_ms = now;
    uint8_t p[PACKET_MAX];
    header(p, (Type)o.type, o.mid);
    memcpy(p + 18, d.nonce, 8);
    put32(p + 26, o.counter);
    p[37] = o.payload_len;
    memcpy(p + HEADER_LEN, o.payload, o.payload_len);
    signAndSend(o.ip, p, HEADER_LEN + o.payload_len);
  }

  // The packet in _fast
  void transmitFast(Dest &d) {
    uint8_t p[PACKET_MAX];
    header(p, FAST, d.fast_mid);
    memcpy(p + 18, d.fast_nonce, 8);
    put32(p + 26, ++d.fast_counter);
    p[37] = _fast_len;
    memcpy(p + HEADER_LEN, _fast, _fast_len);
    signAndSend(d.ip, p, HEADER_LEN + _fast_len);
  }

  void answer(uint32_t ip, Type type, const uint8_t *req, const Sender *s,
              Status st, uint32_t extra = 0) {
    uint8_t p[HEADER_LEN + TAG_LEN];
    header(p, type, req + 10);
    if (s) {
      memcpy(p + 18, s->nonce, 8);
      put32(p + 26, req[3] == FAST ? s->last_fast : s->last_counter);
    }
    if (type == ACK) put32(p + 26, extra);
    memcpy(p + 30, req + 4, 6);
    p[36] = (uint8_t)st;
    signAndSend(ip, p, HEADER_LEN);
  }

  void onData(uint32_t ip, const uint8_t *p, uint32_t) {
    Sender &s = senderFor(p + 4);
    const uint32_t counter = get32(p + 26);
    const bool session = memcmp(p + 18, s.nonce, 8) == 0;

    // Seen already: our ACK was lost, or an early try arrived late. Checked
    // before the session, or a CHALLENGE would make the sender repeat it.
    if (s.last_counter && memcmp(p + 10, s.last_mid, 8) == 0) {
      answer(ip, ACK, p, nullptr, s.last_status, s.last_extra);
      return;
    }
    if (!session || counter <= s.last_counter) {
      answer(ip, CHALLENGE, p, &s, Status::OK);
      return;
    }

    Message m;
    Status st = Status::BAD;
    uint32_t extra = 0;
    if (p[3] == COMMAND) st = _port.command(ip, p + 4, p + HEADER_LEN, p[37], &extra);
    else if (decodePayload(p + HEADER_LEN, p[37], m)) st = _port.received(ip, m);
    if (st != Status::BUSY) {                  // BUSY: the same one may come again
      s.last_counter = counter;
      memcpy(s.last_mid, p + 10, 8);
      s.last_status = st;
      s.last_extra = extra;
    }
    if (st == Status::OK || st >= Status::KEPT) _stats.received++;
    answer(ip, ACK, p, nullptr, st, extra);
  }

  void onFast(uint32_t ip, const uint8_t *p) {
    Sender &s = senderFor(p + 4);
    if (memcmp(p + 18, s.nonce, 8) != 0) {
      answer(ip, CHALLENGE, p, &s, Status::OK);
      return;
    }
    const uint32_t counter = get32(p + 26);
    if (counter <= s.last_fast) return;        // late or repeated
    s.last_fast = counter;
    Message m;
    if (decodePayload(p + HEADER_LEN, p[37], m)) _port.fast(ip, m);
  }

  // Index of the waiting message this answer belongs to, -1 = none
  int waiting(uint32_t ip, const uint8_t *p) const {
    if (memcmp(p + 30, _id, 6) != 0) return -1;
    for (uint8_t k = 0; k < _count; k++) {
      const Outgoing *o = _out[k];
      if (o->tries && o->ip == ip && memcmp(p + 10, o->mid, 8) == 0) return k;
    }
    return -1;
  }

  void onAck(uint32_t ip, const uint8_t *p) {
    const int k = waiting(ip, p);
    if (k < 0) return;
    Result r = Result::BAD;
    switch ((Status)p[36]) {
      case Status::BUSY:   _out[k]->busy = true; return;   // next try decides
      case Status::OK:         r = Result::OK; break;
      case Status::NOBODY:     r = Result::NOBODY; break;
      case Status::NO_CHANNEL: r = Result::NO_CHANNEL; break;
      case Status::KEPT:       r = Result::KEPT; break;
      case Status::STATE_OFF:  r = Result::STATE_OFF; break;
      case Status::STATE_ON:   r = Result::STATE_ON; break;
      case Status::NO_STATE:   r = Result::NO_STATE; break;
      default: break;
    }
    finish((uint8_t)k, r, get32(p + 26));
  }

  void onChallenge(uint32_t ip, const uint8_t *p, uint32_t now) {
    const int k = waiting(ip, p);
    if (k < 0) { onFastChallenge(ip, p, now); return; }
    Outgoing &o = *_out[k];
    Dest &d = destFor(ip);
    const uint32_t last = get32(p + 26);
    // late answer to an earlier try: the session is already the right one
    if (memcmp(d.nonce, p + 18, 8) == 0 && o.counter > last) return;
    if (++o.challenges > MAX_CHALLENGES) return;
    memcpy(d.nonce, p + 18, 8);
    d.counter = last;
    o.tries = 0;
    transmit(o, now);
  }

  void onFastChallenge(uint32_t ip, const uint8_t *p, uint32_t now) {
    if (memcmp(p + 30, _id, 6) != 0) return;
    for (auto &d : _dests) {
      if (d.ip != ip || !d.fast_counter || memcmp(p + 10, d.fast_mid, 8) != 0) continue;
      memcpy(d.fast_nonce, p + 18, 8);
      d.fast_counter = get32(p + 26);
      _port.random(d.fast_mid, sizeof(d.fast_mid));   // the answers to older ones are void
      if (_fast_ip == ip && now - _fast_ms < FAST_REPEAT_MS) transmitFast(d);
      return;
    }
  }

  Port     &_port;
  uint8_t   _id[6];
  uint8_t   _count = 0;
  uint32_t  _tick = 0;                         // age of the table entries
  Outgoing *_out[MAX_OUT] = {};
  Sender    _senders[PEERS];
  Dest      _dests[PEERS];
  Stats     _stats = {};
  uint32_t  _fast_ip = 0;                      // the newest FAST message
  uint32_t  _fast_ms = 0;
  uint8_t   _fast_len = 0;
  uint8_t   _fast[PAYLOAD_MAX] = {};
};

}  // namespace z2s_link
