// tft_touch.h: what LVGL gets from good, failed and false readings
#include <stdio.h>
#include "../../examples/Z2S_Gateway/src/tft/tft_touch.h"
using namespace tft_touch;

static int s_checks = 0, s_bad = 0;
#define CHECK(c) do { ++s_checks; if (!(c)) { ++s_bad; printf("line %d: %s\n", __LINE__, #c); } } while (0)

static uint32_t T = 4294960000u;        // millis() wraps during the tests
struct Run {
  Filter f;
  Out o;
  int cancels = 0;
  Note note = Note::NONE;
  void take(const Frame* fr) {
    T += 20;
    o = f.step(fr, T);
    if (o.cancel) { ++cancels; note = o.note; CHECK(!o.down); }
  }
  // x < 0: no finger with that ID
  void poll(int x0, int y0, int x1 = -1, int y1 = -1, int times = 1) {
    Frame fr;
    fr.on[0] = x0 >= 0; fr.p[0].x = x0; fr.p[0].y = y0;
    fr.on[1] = x1 >= 0; fr.p[1].x = x1; fr.p[1].y = y1;
    while (times--) take(&fr);
  }
  void fail(int times) { while (times--) take(nullptr); }
  bool at(int x, int y) const { return o.down && o.p.x == x && o.p.y == y; }
};

int main() {
  {  // registers
    Frame f;
    uint8_t d[REG_LEN] = {1, 0x80, 80, 0x00, 170};
    CHECK(decode(d, f) && f.on[0] && !f.on[1] && f.p[0].x == 80 && f.p[0].y == 170);
    d[1] = 0x40; CHECK(decode(d, f) && !f.on[0]);               // lifted
    uint8_t two[REG_LEN] = {2, 0x80, 1, 0x10, 2, 0, 0, 0x81, 3, 0x01, 4};
    CHECK(decode(two, f) && f.on[0] && f.on[1] && f.p[1].x == 1 && f.p[0].x == 259 && f.p[0].y == 260);
    uint8_t ff[REG_LEN]; for (auto& b : ff) b = 0xFF;
    CHECK(!decode(ff, f));
    uint8_t out[REG_LEN] = {1, 0x81, 0x40, 0x00, 1};            // x = 320
    CHECK(!decode(out, f));
    uint8_t none[REG_LEN] = {0, 0xFF, 0xFF, 0xFF, 0xFF};
    CHECK(decode(none, f) && !f.on[0]);
  }
  {  // a tap, one missed poll inside it
    Run r;
    r.poll(50, 60); CHECK(r.at(50, 60));
    r.poll(-1, 0);  CHECK(r.at(50, 60));
    r.poll(51, 60); CHECK(r.at(51, 60));
    r.poll(-1, 0, -1, 0, 2); CHECK(!r.o.down && !r.cancels);
  }
  {  // the chip stops answering after a tap: no touch at the old place
    Run r;
    r.poll(80, 170, -1, 0, 3); r.poll(-1, 0, -1, 0, 3);
    for (int k = 0; k < 200; ++k) { r.fail(1); CHECK(!r.o.down); }
    CHECK(!r.cancels);
    r.poll(290, 30); CHECK(r.at(290, 30));
  }
  {  // it answers every other time: the finger stays where it is
    Run r;
    for (int k = 0; k < 50; ++k) { r.poll(290, 30); CHECK(r.at(290, 30)); r.fail(1); CHECK(r.at(290, 30)); }
    CHECK(!r.cancels);
    r.fail(10); CHECK(!r.o.down && r.cancels == 1 && r.note == Note::LOST);
  }
  {  // restart of the chip: after 1 s, then every 5 s
    Run r;
    int resets = 0;
    for (int k = 0; k < 600; ++k) { r.fail(1); resets += r.f.resetDue(T); }
    CHECK(resets == 3);
    r.poll(-1, 0); CHECK(!r.f.resetDue(T));
  }
  {  // a false touch, then a finger: a press of its own, and no way back
    Run r;
    for (int k = 0; k < 100; ++k) r.poll(160 + k % 5, 60);
    CHECK(r.o.down && !r.cancels);
    r.poll(160, 60, 290, 430); CHECK(!r.o.down && r.cancels == 1 && r.note == Note::TAKEN_OVER);
    r.poll(160, 60, 290, 430); CHECK(r.at(290, 430));
    r.poll(160, 60, 290, 430, 5); CHECK(r.at(290, 430));
    r.poll(160, 60, -1, 0, 2); CHECK(!r.o.down);
    r.poll(160, 60, -1, 0, 50); CHECK(!r.o.down && r.cancels == 1);
    r.poll(160, 60, 290, 430); CHECK(r.at(290, 430));           // the next tap
    r.poll(-1, 0, -1, 0, 2); r.poll(160, 60); CHECK(r.at(160, 60));
  }
  {  // alone it is given up after 10 s
    Run r;
    r.poll(160, 60, -1, 0, 500); CHECK(r.o.down);
    r.poll(160, 60, -1, 0, 2); CHECK(!r.o.down && r.cancels == 1 && r.note == Note::STUCK);
    r.poll(160, 60, -1, 0, 900); CHECK(!r.o.down && r.cancels == 1);
  }
  {  // a second finger during a drag changes nothing
    Run r;
    for (int k = 0; k < 100; ++k) { r.poll(50 + k * 2, 60, k > 20 ? 300 : -1, 400); CHECK(r.at(50 + k * 2, 60)); }
    r.poll(-1, 0, 300, 400, 3); CHECK(!r.o.down && !r.cancels);
  }
  printf("%s (%d checks)\n", s_bad ? "FAILED" : "OK", s_checks);
  return s_bad != 0;
}
