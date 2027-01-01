#pragma once

// ============================================================================
// Z2S TFT - from the touch chip's registers to one finger for LVGL. No Arduino
// or LVGL here: tools/touch_host_test runs it on a PC. UI task only.
//
// Keeps false touches away from LVGL:
// - a read that failed is not a touch. LovyanGFX's getTouch() reports one then,
//   at a leftover position, for as long as the chip doesn't answer: the display
//   looks frozen, and a dial jumps between that place and the finger;
// - a touch that stays in one place for STUCK_MS is not a finger. It is given
//   up and ignored until it ends;
// - a second finger doesn't pull the first one's knob to itself. It takes over
//   only from a touch that has rested for REST_MS, and then as a new press.
// ============================================================================

#include <stddef.h>
#include <stdint.h>

namespace tft_touch {

constexpr uint8_t  REG        = 0x02;     // number of points, then 6 bytes each
constexpr size_t   REG_LEN    = 11;       // both points, without the last two bytes
constexpr int16_t  RAW_W      = 320, RAW_H = 480;
constexpr uint8_t  LIFT_POLLS = 2;        // one missed poll doesn't end a press
constexpr uint32_t FAIL_MS    = 100;      // a press outlives failed reads this long
constexpr uint32_t REST_MS    = 1000;
constexpr uint32_t STUCK_MS   = 10000;
constexpr int16_t  REST_PX    = 24;       // moving less than this is resting
constexpr uint32_t RESET_MS   = 1000;     // the chip is restarted after failing this long
constexpr uint32_t AGAIN_MS   = 5000;     // and again each time this has passed

struct Point { int16_t x = 0, y = 0; };
struct Frame {                            // one read, by the chip's touch ID
  bool  on[2] = {};
  Point p[2];
};

// false = not something the chip sends: treat it like a failed read
inline bool decode(const uint8_t (&d)[REG_LEN], Frame& f) {
  f = Frame();
  const uint8_t n = d[0] & 0x0F;
  if (n > 2) return false;
  for (uint8_t k = 0; k < n; ++k) {
    const uint8_t* b = d + 1 + k * 6;
    const uint8_t event = b[0] >> 6;      // 0 down, 1 up, 2 contact, 3 nothing
    if (event == 1 || event == 3) continue;
    Point p;
    p.x = static_cast<int16_t>((b[0] & 0x0F) << 8 | b[1]);
    p.y = static_cast<int16_t>((b[2] & 0x0F) << 8 | b[3]);
    if (p.x >= RAW_W || p.y >= RAW_H) return false;
    uint8_t id = b[2] >> 4;
    if (id > 1 || f.on[id]) id = k;
    if (f.on[id]) return false;
    f.on[id] = true;
    f.p[id]  = p;
  }
  return true;
}

enum class Note : uint8_t { NONE, STUCK, TAKEN_OVER, LOST };   // why cancel

struct Out {
  bool  down   = false;
  Point p;
  bool  cancel = false;    // drop the running press without a release or a click
  Note  note   = Note::NONE;
  Point at;                // with a note: where that touch was
};

class Filter {
 public:
  // f = nullptr: the read failed
  Out step(const Frame* f, uint32_t now) {
    Out o;
    if (!f) {
      if (!_failing) { _failing = true; _fail_ms = _reset_ms = now; _first_reset = true; }
      if (_cur >= 0 && now - _fail_ms >= FAIL_MS) drop(o, Note::LOST);
      if (_cur < 0 && now - _fail_ms >= FAIL_MS) _t[0] = _t[1] = Touch();
      return out(o);
    }
    _failing = false;
    for (int8_t k = 0; k < 2; ++k) {
      Touch& t = _t[k];
      if (!f->on[k]) {
        if (t.used && ++t.miss >= LIFT_POLLS) { t = Touch(); if (_cur == k) _cur = -1; }
        continue;
      }
      if (!t.used) {
        t = Touch();
        t.used = t.fresh = true;
      }
      t.miss = 0;
      t.p = f->p[k];
      if (t.fresh || far(t.p, t.rest)) { t.rest = t.p; t.rest_ms = now; }
    }
    if (_cur >= 0 && now - _t[_cur].rest_ms >= STUCK_MS) drop(o, Note::STUCK);
    for (int8_t k = 0; k < 2; ++k) {
      Touch& t = _t[k];
      if (!t.fresh) continue;
      if (_cur >= 0) {
        if (now - _t[_cur].rest_ms < REST_MS) { t.fresh = false; continue; }
        drop(o, Note::TAKEN_OVER);        // t is still fresh: pressed on the next poll
      }
      if (o.cancel) continue;             // LVGL sees the release first
      t.fresh = false;
      _cur = k;
    }
    return out(o);
  }

  // true = time to restart the chip, which hasn't answered for a while
  bool resetDue(uint32_t now) {
    if (!_failing || now - _reset_ms < (_first_reset ? RESET_MS : AGAIN_MS)) return false;
    _first_reset = false;
    _reset_ms = now;
    return true;
  }

 private:
  struct Touch {
    bool     used = false, fresh = false;
    uint8_t  miss = 0;
    Point    p, rest;
    uint32_t rest_ms = 0;
  };
  static bool far(Point a, Point b) {
    const int dx = a.x - b.x, dy = a.y - b.y;
    return dx * dx + dy * dy > REST_PX * REST_PX;
  }
  void drop(Out& o, Note why) {
    o.cancel = true;
    o.note   = why;
    o.at     = _t[_cur].p;
    _cur = -1;
  }
  Out& out(Out& o) {
    if (_cur >= 0) { o.down = true; o.p = _t[_cur].p; }
    return o;
  }

  Touch    _t[2];
  int8_t   _cur = -1;                     // the one LVGL gets
  bool     _failing = false, _first_reset = true;
  uint32_t _fail_ms = 0, _reset_ms = 0;
};

}  // namespace tft_touch
