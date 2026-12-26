#pragma once

// Channels of one gateway on the display of another one: states, and control
// where the other gateway allows it.
// Runs on top of the gateway link (z2s_link_core.h, type COMMAND). No Arduino,
// no sockets: tools/link_host_test and extras/tft/sim run it on a PC.
//
// The gateway with the display (Viewer) sends the list of channels it shows
// (WATCH), again every 30 s. The other one (Source) keeps that list in RAM
// for 100 s, sends every channel once and then only what has changed. It needs
// no settings. For the layout editor the Viewer asks for the channels there
// are (LIST), a few per packet.
//
// First byte of the payload, after the kinds 1-3 of z2s_remote_core.h:
//   WATCH      4, version, u16 token, flags, count, channel numbers
//   STATE      5, version, u16 token, records
//   LIST       6, version, u16 token, first
//   LIST_PART  7, version, u16 token, total, first, count,
//              count x (channel, kind, name length, name)
//   CONTROL    8, version, u16 token, channel, Control, part, i32 value
// The ACK of a CONTROL brings a Reply. The channel must be in the running
// WATCH with this token. A command is worth something only right after the
// tap: the Viewer gives it up after CONTROL_MS, and a Source whose loop() was
// blocked for longer than STALL_MS refuses what has piled up.
// The token is made up by the Viewer; the answers carry it, so late ones of
// an older list are ignored. Firmware without this answers BAD.
//
// Not thread safe: everything is called from loop().

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "z2s_channel_snapshot.h"
#include "z2s_link_core.h"

namespace z2s_share {

using z2s_link::Result;
using z2s_link::Status;

constexpr uint8_t  VERSION       = 1;
constexpr uint8_t  WATCH = 4, STATE = 5, LIST = 6, LIST_PART = 7,
                           CONTROL = 8;
constexpr uint8_t  WATCH_ALL     = 0x01;    // send every channel again, with names

constexpr uint8_t  MAX_CHANNELS  = 64;      // per Viewer and Source
constexpr uint8_t  MAX_WATCHERS  = 2;       // displays one gateway sends to
constexpr uint8_t  MAX_GATEWAYS  = 4;       // gateways one display shows

constexpr uint32_t LEASE_MS      = 100000;
constexpr uint32_t RENEW_MS      = 30000;
constexpr uint32_t RETRY_MS      = 10000;
constexpr uint32_t OLD_RETRY_MS  = 60000;
constexpr uint32_t BACKOFF_MS    = 5000;
constexpr uint32_t POLL_MS       = 20;      // one channel is read this often
constexpr uint32_t CHANNEL_MS    = 1000;    // one channel is sent at most this often
constexpr uint32_t LIST_WAIT_MS  = 12000;
constexpr uint8_t  LOST_AFTER    = 2;       // tries without an answer
constexpr uint32_t CONTROL_MS    = 3000;    // tap to answer
constexpr uint32_t STALL_MS      = 2000;
constexpr uint32_t STALL_REST_MS = 500;
constexpr uint8_t  MAX_CONTROLS  = 4;       // taps waiting in the Viewer

enum Control : uint8_t {
  // value = the state the display showed: the channel is toggled like on its
  // own display, but only when it still has that state
  CTL_SWITCH    = 1,
  CTL_VALUE     = 2,   // %, part 1 = colour
  CTL_HVAC_TEMP = 3,   // 0.01 degrees
  CTL_HVAC_MODE = 4,   // SUPLA_HVAC_MODE_*
  CTL_COLOR     = 15,  // 0xRRGGBB, the brightness stays
  CTL_WHITE     = 16,  // %, part = temperature 0 (warm)..100, NO_CCT = none
};

constexpr uint8_t NO_CCT = 0xFF;

enum class Reply : uint8_t {
  NONE = 0,
  DONE,
  NOT_ALLOWED,         // switched off there
  NOT_POSSIBLE,        // not with this channel
  NOT_READY,           // unknown token (restarted), or too late
};

// Ids of the messages: bit 7 = command, bit 6 = ours, bit 5 = Viewer
constexpr uint8_t  ID_SHARE  = 0xC0;
constexpr uint8_t  ID_VIEWER = 0x20;
constexpr uint8_t  ID_CONTROL = 0x10;       // of the Viewer

inline void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
inline uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

inline bool isShare(const uint8_t *data, size_t len) {
  return len > 0 && data[0] >= WATCH && data[0] <= CONTROL;
}

/*****************************************************************************/
// One channel in a STATE packet: length of the rest, then
//   channel, kind, flags, style, battery, rssi, bits of the values, values
//   HVAC: mode, i16 min, i16 max
//   GPM:  precision, text before, text after (each with a length byte)
//   F_NAME: name (with a length byte)
//   F_LIGHT: L_ bits, temperature, red, green, blue. Last, so that firmware
//            before 1.9.65 skips it

enum : uint8_t {
  F_ONLINE = 1, F_ON = 2, F_READONLY = 4, F_HEATING = 8, F_COOLING = 16,
  F_SCHEDULE = 32, F_NAME = 64, F_LIGHT = 128,
};
enum : uint8_t { L_COLOR = 1, L_WHITE = 2 };
constexpr size_t RECORD_MAX = 1 + 7 + 16 + 1 + 2 * (1 + TFT_UNIT_LEN) + 1 + TFT_NAME_LEN;

inline bool isLight(const TftChSnap &s) {
  return s.kind == TFT_CK_DIMMER || s.kind == TFT_CK_RGB || s.kind == TFT_CK_DIMMER_RGB;
}

inline uint8_t *putText(uint8_t *p, const char *s, size_t cap) {
  const size_t n = strnlen(s, cap - 1);
  *p++ = (uint8_t)n;
  memcpy(p, s, n);
  return p + n;
}

// name: nullptr = without. Returns the length.
inline size_t encodeRecord(uint8_t *out, const TftChSnap &s, const char *name) {
  uint8_t *p = out + 1;
  *p++ = s.ch;
  *p++ = s.kind;
  *p++ = (uint8_t)((s.online ? F_ONLINE : 0) | (s.on ? F_ON : 0) |
                   (s.readonly ? F_READONLY : 0) | (s.hvac_heating ? F_HEATING : 0) |
                   (s.hvac_cooling ? F_COOLING : 0) | (s.hvac_schedule ? F_SCHEDULE : 0) |
                   (name ? F_NAME : 0) | (isLight(s) ? F_LIGHT : 0));
  *p++ = s.style;
  *p++ = s.battery;
  *p++ = (uint8_t)s.rssi;
  *p++ = s.v_valid & 0x0F;
  for (uint8_t i = 0; i < 4; i++) {
    if (!s.has(i)) continue;
    uint32_t bits;
    memcpy(&bits, &s.v[i], 4);
    z2s_link::put32(p, bits);
    p += 4;
  }
  if (s.kind == TFT_CK_HVAC) {
    *p++ = s.hvac_mode;
    put16(p, (uint16_t)s.hvac_min); p += 2;
    put16(p, (uint16_t)s.hvac_max); p += 2;
  } else if (s.kind == TFT_CK_GPM) {
    *p++ = s.precision;
    p = putText(p, s.unit_before, sizeof(s.unit_before));
    p = putText(p, s.unit_after, sizeof(s.unit_after));
  }
  if (name) p = putText(p, name, TFT_NAME_LEN);
  if (isLight(s)) {
    *p++ = (uint8_t)((s.can_color ? L_COLOR : 0) | (s.can_white ? L_WHITE : 0));
    *p++ = s.cct;
    *p++ = (uint8_t)(s.rgb >> 16);
    *p++ = (uint8_t)(s.rgb >> 8);
    *p++ = (uint8_t)s.rgb;
  }
  out[0] = (uint8_t)(p - out - 1);
  return (size_t)(p - out);
}

struct Record {
  TftChSnap snap;
  bool      has_name;
  char      name[TFT_NAME_LEN];
};

struct Reader {
  const uint8_t *p, *end;
  bool ok = true;
  Reader(const uint8_t *b, const uint8_t *e) : p(b), end(e) {}
  bool need(size_t n) { return ok = ok && (size_t)(end - p) >= n; }
  uint8_t  u8()  { return need(1) ? *p++ : 0; }
  uint16_t u16() { if (!need(2)) return 0; p += 2; return get16(p - 2); }
  float    f32() {
    if (!need(4)) return 0;
    const uint32_t bits = z2s_link::get32(p);
    float v;
    memcpy(&v, &bits, 4);
    p += 4;
    return v;
  }
  void text(char *out, size_t cap) {
    const uint8_t n = u8();
    out[0] = '\0';
    if (!need(n) || n >= cap) { ok = false; return; }
    memcpy(out, p, n);
    out[n] = '\0';
    p += n;
  }
};

// Takes one record from 'r'. False: damaged, stop reading.
inline bool decodeRecord(Reader &r, Record &out) {
  const uint8_t len = r.u8();
  if (!r.need(len)) return false;
  Reader q(r.p, r.p + len);
  r.p += len;                                  // more fields may follow later
  TftChSnap &s = out.snap;
  s = TftChSnap();
  s.ch   = q.u8();
  s.kind = q.u8();
  const uint8_t f = q.u8();
  s.online        = f & F_ONLINE;
  s.on            = f & F_ON;
  s.readonly      = f & F_READONLY;
  s.hvac_heating  = f & F_HEATING;
  s.hvac_cooling  = f & F_COOLING;
  s.hvac_schedule = f & F_SCHEDULE;
  s.style   = q.u8();
  s.battery = q.u8();
  s.rssi    = (int8_t)q.u8();
  s.v_valid = q.u8() & 0x0F;
  for (uint8_t i = 0; i < 4; i++)
    if (s.has(i)) s.v[i] = q.f32();
  if (s.kind == TFT_CK_HVAC) {
    s.hvac_mode = q.u8();
    s.hvac_min  = (int16_t)q.u16();
    s.hvac_max  = (int16_t)q.u16();
  } else if (s.kind == TFT_CK_GPM) {
    s.precision = q.u8();
    q.text(s.unit_before, sizeof(s.unit_before));
    q.text(s.unit_after, sizeof(s.unit_after));
  }
  out.name[0]  = '\0';
  out.has_name = f & F_NAME;
  if (out.has_name) q.text(out.name, sizeof(out.name));
  if (f & F_LIGHT) {
    const uint8_t can = q.u8();
    s.can_color = can & L_COLOR;
    s.can_white = can & L_WHITE;
    s.cct = q.u8();
    for (uint8_t i = 0; i < 3; i++) s.rgb = s.rgb << 8 | q.u8();
  }
  if (s.kind > TFT_CK_OTHER) s.kind = TFT_CK_OTHER;   // from newer firmware
  return q.ok;
}

/*****************************************************************************/
// The gateway whose channels are shown elsewhere

class SourcePort {
 public:
  virtual ~SourcePort() = default;
  // Queues a command on the link; false = no room
  virtual bool send(uint32_t ip, const uint8_t *data, size_t len, uint16_t id) = 0;
  virtual bool read(uint8_t ch, TftChSnap &out) = 0;   // false = no such channel
  virtual void name(uint8_t ch, char *out, size_t cap) = 0;
  virtual uint16_t count() = 0;
  virtual uint8_t  list(uint16_t first, uint8_t *out, uint8_t max) = 0;
  virtual bool controlAllowed() = 0;
  // false = not possible
  virtual bool control(uint32_t ip, uint8_t ch, Control what, uint8_t part, int32_t value) = 0;
};

class Source {
 public:
  explicit Source(SourcePort &port) : _port(port) {}
  ~Source() { for (auto *w : _watch) free(w); }
  Source(const Source &) = delete;
  Source &operator=(const Source &) = delete;

  // WATCH, LIST or CONTROL from the gateway with the display
  Status received(uint32_t ip, const uint8_t *data, size_t len, uint32_t now,
                  uint32_t *extra) {
    if (len < 5 || data[1] != VERSION) return Status::BAD;
    const uint16_t token = get16(data + 2);
    if (data[0] == CONTROL) {
      if (len < 11) return Status::BAD;
      *extra = (uint32_t)control(ip, token, data + 4, now);
      return Status::OK;
    }
    if (data[0] == LIST) {
      _list = {true, ip, token, data[4]};
      return Status::OK;
    }
    if (len < 6 || data[5] > MAX_CHANNELS || len != 6u + data[5]) return Status::BAD;
    const uint8_t n = data[5];
    Watcher *w = find(ip, token);
    if (!n) {                                  // nothing shown any more
      if (w) drop(w);
      return Status::OK;
    }
    if (!w) w = add(ip, token, now);
    if (!w) return Status::BUSY;
    w->lease_ms = now;
    w->fails    = 0;
    w->wait     = false;
    if (w->token != token || w->count != n || memcmp(w->ch, data + 6, n) != 0) {
      memset(w->item, 0, sizeof(w->item));
      w->token  = token;
      w->count  = n;
      w->next   = 0;
      memcpy(w->ch, data + 6, n);
      w->gen++;                                // what is on its way is void
      all(*w);
    } else if (data[4] & WATCH_ALL) {
      all(*w);
    }
    return Status::OK;
  }

  void loop(uint32_t now) {
    if (now - _loop_ms > STALL_MS) { _stalled = true; _stall_ms = now; }
    else if (now - _stall_ms > STALL_REST_MS) _stalled = false;
    _loop_ms = now;
    for (auto *&w : _watch)
      if (w && now - w->lease_ms >= LEASE_MS) drop(w);
    poll(now);
    if (_flight.id) return;
    if (_list.open) { sendList(); return; }
    for (uint8_t k = 0; k < MAX_WATCHERS; k++) {
      _turn = (uint8_t)((_turn + 1) % MAX_WATCHERS);
      Watcher *w = _watch[_turn];
      if (w && !(w->wait && (int32_t)(now - w->wait_ms) < 0) && sendStates(*w, now)) return;
    }
  }

  void finished(uint16_t id, Result r, uint32_t now) {
    if (!_flight.id || id != _flight.id) return;
    const Flight f = _flight;
    _flight = Flight();
    Watcher *w = f.watcher;
    if (!w || !w->count || w->gen != f.gen) return;
    if (r == Result::OK) { w->fails = 0; return; }
    for (uint8_t i = 0; i < w->count; i++)     // again, later
      if (f.items & (1ULL << i)) {
        w->item[i].dirty = true;
        if (f.names & (1ULL << i)) w->item[i].name = true;
      }
    if (r == Result::NO_CHANNEL || r == Result::BAD || ++w->fails >= 3) { drop(w); return; }
    w->wait    = true;
    w->wait_ms = now + BACKOFF_MS;
  }

  uint8_t watchers() const {
    uint8_t n = 0;
    for (auto *w : _watch) n += w != nullptr;
    return n;
  }

 private:
  struct Item {
    uint32_t hash;                             // of the state sent last
    uint32_t sent_ms;
    bool     dirty, name, sent;
  };
  struct Watcher {
    uint32_t ip, lease_ms, wait_ms;
    uint16_t token;
    uint8_t  count, next, fails, gen;
    bool     wait;
    uint8_t  ch[MAX_CHANNELS];
    Item     item[MAX_CHANNELS];
  };
  struct Flight {
    uint16_t id = 0;                           // 0 = none
    Watcher *watcher = nullptr;
    uint8_t  gen = 0;
    uint64_t items = 0, names = 0;
  };
  struct ListRequest { bool open; uint32_t ip; uint16_t token; uint8_t first; };

  // The lowest bits of the token are the place of this gateway in the list of
  // the display: the same gateway may be there twice, by name and by address
  Watcher *find(uint32_t ip, uint16_t token) {
    for (auto *w : _watch)
      if (w && w->ip == ip && (w->token & (MAX_GATEWAYS - 1)) == (token & (MAX_GATEWAYS - 1)))
        return w;
    return nullptr;
  }

  Reply control(uint32_t ip, uint16_t token, const uint8_t *p, uint32_t now) {
    const uint8_t ch    = p[0];
    const auto    what  = (Control)p[1];
    const uint8_t part  = p[2];
    const int32_t value = (int32_t)z2s_link::get32(p + 3);
    if (!_port.controlAllowed()) return Reply::NOT_ALLOWED;
    const Watcher *w = find(ip, token);
    if (!w || w->token != token || !memchr(w->ch, ch, w->count) ||
        _stalled || now - _loop_ms > STALL_MS)
      return Reply::NOT_READY;
    TftChSnap s;
    if (!read(ch, s) || !possible(s, what)) return Reply::NOT_POSSIBLE;
    const bool skip = what == CTL_SWITCH && s.on != (value != 0);
    if (!skip && !_port.control(ip, ch, what, part, value)) return Reply::NOT_POSSIBLE;
    for (auto *x : _watch)                     // the new state goes out at once
      for (uint8_t i = 0; x && i < x->count; i++)
        if (x->ch[i] == ch) { x->item[i].dirty = true; x->item[i].sent = false; }
    return Reply::DONE;
  }

  static bool possible(const TftChSnap &s, Control what) {
    const bool light = isLight(s);
    const bool hvac  = s.kind == TFT_CK_HVAC && !s.readonly;
    switch (what) {
      case CTL_SWITCH:    return light || hvac || s.kind == TFT_CK_RELAY || s.kind == TFT_CK_VALVE;
      case CTL_VALUE:     return light || s.kind == TFT_CK_SHUTTER;
      case CTL_HVAC_TEMP:
      case CTL_HVAC_MODE: return hvac;
      case CTL_COLOR:     return light && s.can_color;
      case CTL_WHITE:     return light && s.can_white;
    }
    return false;
  }

  Watcher *add(uint32_t ip, uint16_t token, uint32_t now) {
    for (auto *&w : _watch) {
      if (w) continue;
      w = static_cast<Watcher *>(calloc(1, sizeof(Watcher)));
      if (w) { w->ip = ip; w->token = token; w->lease_ms = now; }
      return w;
    }
    return nullptr;
  }

  void drop(Watcher *d) {
    if (_flight.watcher == d) _flight.watcher = nullptr;
    for (auto *&w : _watch) if (w == d) w = nullptr;
    free(d);
  }

  static void all(Watcher &w) {
    for (uint8_t i = 0; i < w.count; i++) w.item[i].dirty = w.item[i].name = true;
  }

  // The signal strength changes all the time and doesn't count
  static uint32_t hashOf(TftChSnap s) {
    s.rssi = 0;
    uint8_t rec[RECORD_MAX];
    const size_t n = encodeRecord(rec, s, nullptr);
    uint32_t h = 2166136261u;
    for (size_t k = 0; k < n; k++) h = (h ^ rec[k]) * 16777619u;
    return h;
  }

  bool read(uint8_t ch, TftChSnap &s) {
    const bool ok = _port.read(ch, s);
    if (!ok) { s = TftChSnap(); s.ch = ch; }   // kind NONE: deleted
    return ok;
  }

  // One channel at a time, so loop() stays short
  void poll(uint32_t now) {
    if (now - _poll_ms < POLL_MS) return;
    _poll_ms = now;
    for (uint8_t k = 0; k < MAX_WATCHERS; k++) {
      _poll_turn = (uint8_t)((_poll_turn + 1) % MAX_WATCHERS);
      Watcher *w = _watch[_poll_turn];
      if (!w) continue;
      Item &it = w->item[w->next];
      if (!it.dirty) {
        TftChSnap s;
        read(w->ch[w->next], s);
        if (hashOf(s) != it.hash) it.dirty = true;
      }
      w->next = (uint8_t)((w->next + 1) % w->count);
      return;
    }
  }

  uint16_t newId() {
    if (!++_seq) _seq = 1;
    return (uint16_t)((_seq << 8) | ID_SHARE);
  }

  bool sendStates(Watcher &w, uint32_t now) {
    uint8_t p[z2s_link::PAYLOAD_MAX];
    p[0] = STATE;
    p[1] = VERSION;
    put16(p + 2, w.token);
    size_t n = 4;
    Flight f;
    for (uint8_t i = 0; i < w.count; i++) {
      Item &it = w.item[i];
      if (!it.dirty || (it.sent && now - it.sent_ms < CHANNEL_MS)) continue;
      TftChSnap s;
      const bool exists = read(w.ch[i], s);
      char name[TFT_NAME_LEN] = "";
      if (it.name && exists) _port.name(w.ch[i], name, sizeof(name));
      uint8_t rec[RECORD_MAX];
      const size_t l = encodeRecord(rec, s, it.name ? name : nullptr);
      if (n + l > sizeof(p)) break;            // the rest goes next time
      memcpy(p + n, rec, l);
      n += l;
      f.items |= 1ULL << i;
      if (it.name) f.names |= 1ULL << i;
      _hash[i] = hashOf(s);
    }
    if (!f.items) return false;
    f.id = newId();
    if (!_port.send(w.ip, p, n, f.id)) return false;
    for (uint8_t i = 0; i < w.count; i++) {
      if (!(f.items & (1ULL << i))) continue;
      Item &it = w.item[i];
      it.hash    = _hash[i];
      it.sent_ms = now;
      it.sent    = true;
      it.dirty   = it.name = false;
    }
    f.watcher = &w;
    f.gen     = w.gen;
    _flight   = f;
    return true;
  }

  void sendList() {
    uint8_t p[z2s_link::PAYLOAD_MAX];
    const uint16_t total = _port.count();
    p[0] = LIST_PART;
    p[1] = VERSION;
    put16(p + 2, _list.token);
    p[4] = (uint8_t)(total > 255 ? 255 : total);
    p[5] = _list.first;
    p[6] = 0;
    size_t n = 7;
    uint8_t ids[16];
    const uint8_t m = _port.list(_list.first, ids, sizeof(ids));
    for (uint8_t i = 0; i < m; i++) {
      TftChSnap s;
      char name[TFT_NAME_LEN] = "";
      if (read(ids[i], s)) _port.name(ids[i], name, sizeof(name));
      if (n + 3 + strlen(name) > sizeof(p)) break;
      p[n++] = ids[i];
      p[n++] = s.kind;
      n = (size_t)(putText(p + n, name, sizeof(name)) - p);
      p[6]++;
    }
    const uint16_t id = newId();
    if (!_port.send(_list.ip, p, n, id)) return;
    _list.open = false;
    _flight = Flight();
    _flight.id = id;
  }

  SourcePort &_port;
  Watcher    *_watch[MAX_WATCHERS] = {};       // allocated while in use
  Flight      _flight;
  ListRequest _list = {};
  uint32_t    _poll_ms = 0;
  uint32_t    _loop_ms = 0, _stall_ms = 0;
  bool        _stalled = false;
  uint32_t    _hash[MAX_CHANNELS];             // sendStates() only
  uint8_t     _turn = 0, _poll_turn = 0, _seq = 0;
};

/*****************************************************************************/
// The gateway with the display

enum class Contact : uint8_t {
  NONE = 0,       // nothing shown from it
  WAITING,        // not answered yet
  OK,
  NO_HOST,        // name not found
  NO_ANSWER,
  OLD_FIRMWARE,   // answers, but doesn't know this
  BUSY,           // sends to other displays already
  NO_KEY,
};

class ViewerPort {
 public:
  virtual ~ViewerPort() = default;
  virtual bool send(const char *to, const uint8_t *data, size_t len, uint16_t id) = 0;
  virtual uint16_t random() = 0;
  virtual void state(uint8_t gw, const Record &r) = 0;
  virtual void contact(uint8_t gw, Contact c) = 0;
  virtual void listItem(uint8_t gw, uint8_t ch, uint8_t kind, const char *name) = 0;
  virtual void listDone(uint8_t gw, bool ok) = 0;
  // Gives up a message, without finished()
  virtual void cancel(uint16_t id) = 0;
  // End of a control(): OK with a Reply, BAD = old firmware there, or not delivered
  virtual void controlDone(uint8_t gw, uint8_t ch, Result r, Reply reply) = 0;
};

class Viewer {
 public:
  explicit Viewer(ViewerPort &port) : _port(port) {}
  Viewer(const Viewer &) = delete;
  Viewer &operator=(const Viewer &) = delete;

  // Channels to show from gateway 'gw' (0..MAX_GATEWAYS - 1); n = 0: none
  void watch(uint8_t gw, const char *host, const uint8_t *ch, uint8_t n, uint32_t now) {
    if (gw >= MAX_GATEWAYS) return;
    Gateway &g = _gw[gw];
    if (n > MAX_CHANNELS) n = MAX_CHANNELS;
    const bool same = strcmp(g.host, host) == 0;
    if (same && g.count == n && memcmp(g.ch, ch, n) == 0) return;
    if (!same) {
      copyHost(g.host, host);
      if (_list.active && _list.gw == gw) endList(false);
    }
    const bool had = g.count > 0 && same;
    memcpy(g.ch, ch, n);
    g.count   = n;
    g.token   = newToken(gw);
    g.fails   = 0;
    g.due     = n || had;                      // an empty list ends it there
    g.next_ms = now;
    set(gw, n ? Contact::WAITING : Contact::NONE);
  }

  // All channels of a gateway, for the editor: listItem()..., listDone()
  void list(uint8_t gw, uint32_t now) {
    if (gw >= MAX_GATEWAYS || !_gw[gw].host[0]) return;
    _list = List();
    _list.active  = true;
    _list.send    = true;
    _list.gw      = gw;
    _list.token   = newToken(gw);
    _list.seen_ms = now;
  }

  // A tap on a watched channel; controlDone() follows. A newer value for the
  // same thing replaces one that still waits. false = too many waiting.
  bool control(uint8_t gw, uint8_t ch, Control what, uint8_t part, int32_t value, uint32_t now) {
    if (gw >= MAX_GATEWAYS) return false;
    for (uint8_t k = _ctl_id ? 1 : 0; k < _ctl_count; k++) {
      Tap &t = _ctl[k];
      if (t.gw != gw || t.ch != ch || t.what != what) continue;
      if (t.part != part && what != CTL_WHITE) continue;   // there it is a value too
      t.part  = part;
      t.value = value;
      t.ms    = now;
      return true;
    }
    if (_ctl_count >= MAX_CONTROLS) return false;
    _ctl[_ctl_count++] = {gw, ch, what, part, value, now};
    return true;
  }

  Status received(const uint8_t *data, size_t len, uint32_t now) {
    if (len < 4 || data[1] != VERSION) return Status::BAD;
    const uint16_t token = get16(data + 2);
    if (data[0] == LIST_PART) return listPart(token, data, len, now);
    for (uint8_t k = 0; k < MAX_GATEWAYS; k++) {
      Gateway &g = _gw[k];
      if (!g.count || g.token != token) continue;
      Reader r(data + 4, data + len);
      Record rec;
      while (r.p < r.end) {
        if (!decodeRecord(r, rec)) return Status::BAD;
        if (memchr(g.ch, rec.snap.ch, g.count)) _port.state(k, rec);
      }
      return Status::OK;
    }
    return Status::NO_CHANNEL;                 // not ours any more: stop
  }

  void loop(uint32_t now) {
    controls(now);
    if (_list.active && now - _list.seen_ms >= LIST_WAIT_MS) endList(false);
    if (_flight) return;
    if (_list.active && _list.send) {
      uint8_t p[5] = {LIST, VERSION, 0, 0, _list.next};
      put16(p + 2, _list.token);
      if (submit(_list.gw, p, sizeof(p))) {
        _list.send   = false;
        _flight_list = true;
      }
      return;
    }
    for (uint8_t k = 0; k < MAX_GATEWAYS; k++) {
      _turn = (uint8_t)((_turn + 1) % MAX_GATEWAYS);
      Gateway &g = _gw[_turn];
      if (!g.due || !g.host[0] || (int32_t)(now - g.next_ms) < 0) continue;
      uint8_t p[6 + MAX_CHANNELS];
      p[0] = WATCH;
      p[1] = VERSION;
      put16(p + 2, g.token);
      p[4] = g.again ? WATCH_ALL : 0;
      p[5] = g.count;
      memcpy(p + 6, g.ch, g.count);
      if (submit(_turn, p, 6u + g.count)) {
        _flight_list  = false;
        _flight_token = g.token;
      }
      return;
    }
  }

  void finished(uint16_t id, Result r, uint32_t extra, uint32_t now) {
    if (_ctl_id && id == _ctl_id) {
      const Reply reply = r == Result::OK ? (Reply)extra : Reply::NONE;
      Gateway &g = _gw[_ctl[0].gw];
      if (reply == Reply::NOT_READY && g.count) {   // it may have restarted: watch again
        g.next_ms = now;
        g.again   = true;
      }
      endControl(r, reply);
      return;
    }
    if (!_flight || id != _flight) return;
    _flight = 0;
    if (_flight_list) {
      if (r != Result::OK && _list.active && _list.gw == _flight_gw) endList(false);
      return;
    }
    Gateway &g = _gw[_flight_gw];
    if (g.token != _flight_token) return;      // changed meanwhile: goes again
    if (!g.count) { g.due = false; return; }
    if (r == Result::OK) {
      g.fails   = 0;
      g.again   = false;
      g.next_ms = now + RENEW_MS;
      set(_flight_gw, Contact::OK);
      return;
    }
    if (r == Result::BAD) {
      g.next_ms = now + OLD_RETRY_MS;
      set(_flight_gw, Contact::OLD_FIRMWARE);
      return;
    }
    if (g.fails < 255) g.fails++;
    g.next_ms = now + (g.fails <= 3 ? RETRY_MS : RENEW_MS);
    if (g.fails < LOST_AFTER && g.contact == Contact::OK) return;
    g.again = true;
    set(_flight_gw, r == Result::NO_HOST ? Contact::NO_HOST :
                    r == Result::BUSY ? Contact::BUSY : Contact::NO_ANSWER);
  }

 private:
  struct Gateway {
    char     host[17] = {};
    uint8_t  ch[MAX_CHANNELS] = {};
    uint8_t  count = 0, fails = 0;
    uint16_t token = 0;
    uint32_t next_ms = 0;
    bool     due = false, again = false;
    Contact  contact = Contact::NONE;
  };
  struct Tap {
    uint8_t  gw, ch;
    Control  what;
    uint8_t  part;
    int32_t  value;
    uint32_t ms;
  };
  struct List {
    bool     active = false, send = false;
    uint8_t  gw = 0, next = 0;
    uint16_t token = 0;
    uint32_t seen_ms = 0;
  };

  static void copyHost(char (&dst)[17], const char *src) {
    const size_t n = strnlen(src, sizeof(dst) - 1);
    memcpy(dst, src, n);
    dst[n] = '\0';
  }

  void set(uint8_t gw, Contact c) {
    if (_gw[gw].contact == c) return;
    _gw[gw].contact = c;
    _port.contact(gw, c);
  }

  // One tap at a time, next to the other messages: a gateway that doesn't
  // answer holds nothing up for longer than CONTROL_MS
  void controls(uint32_t now) {
    while (_ctl_count && now - _ctl[0].ms >= CONTROL_MS) {
      if (_ctl_id) _port.cancel(_ctl_id);
      endControl(Result::TIMEOUT, Reply::NONE);
    }
    if (!_ctl_count || _ctl_id) return;
    const Tap &t = _ctl[0];
    const Gateway &g = _gw[t.gw];
    if (!g.count) { endControl(Result::NO_CHANNEL, Reply::NONE); return; }
    uint8_t p[11] = {CONTROL, VERSION, 0, 0, t.ch, t.what, t.part};
    put16(p + 2, g.token);
    z2s_link::put32(p + 7, (uint32_t)t.value);
    const uint16_t id = newId(ID_CONTROL);
    if (_port.send(g.host, p, sizeof(p), id)) _ctl_id = id;
  }

  void endControl(Result r, Reply reply) {
    const Tap t = _ctl[0];
    _ctl_id = 0;
    _ctl_count--;
    for (uint8_t k = 0; k < _ctl_count; k++) _ctl[k] = _ctl[k + 1];
    _port.controlDone(t.gw, t.ch, r, reply);
  }

  uint16_t newId(uint8_t bits) {
    if (!++_seq) _seq = 1;
    return (uint16_t)((_seq << 8) | ID_SHARE | ID_VIEWER | bits);
  }

  uint16_t newToken(uint8_t gw) {              // never one that is in use
    static_assert((MAX_GATEWAYS & (MAX_GATEWAYS - 1)) == 0, "used as a mask");
    for (;;) {
      const uint16_t t = (uint16_t)((_port.random() & ~(MAX_GATEWAYS - 1)) | gw);
      bool used = t < MAX_GATEWAYS || t == _list.token;
      for (auto &g : _gw) used = used || g.token == t;
      if (!used) return t;
    }
  }

  bool submit(uint8_t gw, const uint8_t *data, size_t len) {
    const uint16_t id = newId(0);
    if (!_port.send(_gw[gw].host, data, len, id)) return false;
    _flight    = id;
    _flight_gw = gw;
    return true;
  }

  void endList(bool ok) {
    _list.active = false;
    _port.listDone(_list.gw, ok);
  }

  Status listPart(uint16_t token, const uint8_t *data, size_t len, uint32_t now) {
    if (len < 7) return Status::BAD;
    if (!_list.active || token != _list.token || data[5] != _list.next)
      return Status::OK;                       // late or twice
    Reader r(data + 7, data + len);
    char name[TFT_NAME_LEN];
    for (uint8_t i = 0; i < data[6]; i++) {
      const uint8_t ch = r.u8(), kind = r.u8();
      r.text(name, sizeof(name));
      if (!r.ok) { endList(false); return Status::BAD; }
      _port.listItem(_list.gw, ch, kind, name);
    }
    _list.seen_ms = now;
    const unsigned next = data[5] + data[6];
    if (!data[6] || next >= data[4]) { endList(true); return Status::OK; }
    _list.next = (uint8_t)next;
    _list.send = true;
    return Status::OK;
  }

  ViewerPort &_port;
  Gateway     _gw[MAX_GATEWAYS];
  List        _list;
  uint16_t    _flight = 0;                     // id, 0 = none
  uint16_t    _flight_token = 0;
  uint8_t     _flight_gw = 0;
  bool        _flight_list = false;
  Tap         _ctl[MAX_CONTROLS] = {};         // [0] is on its way when _ctl_id is set
  uint16_t    _ctl_id = 0;
  uint8_t     _ctl_count = 0;
  uint8_t     _turn = 0, _seq = 0;
};

}  // namespace z2s_share
