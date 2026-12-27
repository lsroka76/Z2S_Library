// Host test for src/Z2S_control/Z2S_remote_action.h
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include "../../src/Z2S_control/Z2S_remote_action.h"

using namespace Z2S_Remote;

#define CHECK(c) do { if (!(c)) { \
  printf("FAILED line %d: %s\n", __LINE__, #c); exit(1); } } while (0)

static Snapshot raw(uint32_t type, std::initializer_list<int> bytes,
                    uint32_t function = 1) {
  Snapshot s;
  s.type = type; s.function = function; s.available = true;
  size_t i = 0;
  for (int b : bytes) s.value[i++] = static_cast<uint8_t>(b);
  return s;
}

static int id(const Snapshot& s, Op op, bool impulse = false) {
  return makeCommand(s, op, impulse).id;
}

int main() {
  // no value, no command
  Snapshot off = raw(T_RELAY, {1});
  off.available = false;
  CHECK(!id(off, OP_ON));
  CHECK(!id(raw(T_RELAY, {1}, 0), OP_ON));

  const Snapshot relay = raw(T_RELAY, {1});
  CHECK(id(relay, OP_ON) == 60 && id(relay, OP_OFF) == 70);
  CHECK(id(relay, OP_TOGGLE) == 110 && !id(relay, OP_OPEN));
  CHECK(id(relay, OP_ON, true) == 90 && id(relay, OP_TOGGLE, true) == 90);
  CHECK(!id(relay, OP_OFF, true));       // must not move the gate
  CHECK(!id(relay, OP_NONE) && !id(relay, OP_NONE, true));

  const Snapshot shutter = raw(T_RELAY, {30}, 110);
  CHECK(id(shutter, OP_OPEN) == 40 && id(shutter, OP_CLOSE) == 30);
  CHECK(id(shutter, OP_UP) == 170 && id(shutter, OP_DOWN) == 180);
  CHECK(id(shutter, OP_STOP) == 100 && id(shutter, OP_TOGGLE) == 160);
  CHECK(id(shutter, OP_OPEN_OR_STOP) == 140);
  CHECK(id(shutter, OP_CLOSE_OR_STOP) == 150 && !id(shutter, OP_ON));

  CHECK(id(raw(T_VALVE, {0}), OP_TOGGLE) == 20);   // open: close it
  CHECK(id(raw(T_VALVE, {1}), OP_TOGGLE) == 10);
  CHECK(id(raw(T_VALVE, {1}), OP_OPEN) == 10 && !id(raw(T_VALVE, {1}), OP_ON));

  CHECK(!id(raw(T_THERMOMETER, {1}), OP_ON));
  CHECK(!id(raw(T_BINARY, {1}), OP_TOGGLE));

  // lights: what we send is what the other gateway reads
  auto light = [](const Snapshot& s, Op op) {
    const Command c = makeCommand(s, op, false);
    CHECK(c.id == A_SET_RGBW && c.length == 16);
    const LightCommand l = parseLight(c.params, c.length, 19);
    CHECK(l.valid && !l.hasValues() && !l.command);
    return l.on_off;
  };
  CHECK(light(raw(T_DIMMER, {0}), OP_ON) == 1);
  CHECK(light(raw(T_DIMMER, {40}), OP_OFF) == 0);
  CHECK(light(raw(T_DIMMER, {40}), OP_TOGGLE) == 0);
  CHECK(light(raw(T_DIMMER, {0, 50}), OP_TOGGLE) == 1);    // no colour part
  CHECK(light(raw(T_RGB, {50, 0}), OP_TOGGLE) == 1);       // no white part
  CHECK(light(raw(T_DIMMER_RGB, {0, 50}), OP_TOGGLE) == 0);
  CHECK(!id(raw(T_DIMMER, {40}), OP_OPEN));

  auto mode = [](int now, Op op) {
    const Command c = makeCommand(raw(T_HVAC, {0, now}), op, false);
    CHECK(c.id == A_HVAC_SET && c.length == 11);
    return c.params[4];
  };
  CHECK(mode(1, OP_ON) == 8 && mode(2, OP_OFF) == 1);
  CHECK(mode(1, OP_TOGGLE) == 8 && mode(0, OP_TOGGLE) == 8);
  CHECK(mode(2, OP_TOGGLE) == 1);

  // received light commands
  uint8_t p[16] = {50, 0xFF, 1, 2, 3, 0, 0, 0xFF, 0xFF, 0xFF};
  LightCommand l = parseLight(p, 16, 19);
  CHECK(l.valid && l.hasValues() && l.brightness == 50);
  CHECK(l.color_brightness == -1 && l.white_temp == -1 && l.on_off == -1);
  CHECK(l.blue == 1 && l.green == 2 && l.red == 3 && l.command == 0);
  CHECK(!parseLight(p, 15, 19).valid && !parseLight(nullptr, 16, 19).valid);
  for (auto bad : {std::initializer_list<int>{0, 101}, {1, 0xFE}, {9, 101},
                   {5, 1}, {6, 1}, {7, 2}, {8, 20}, {10, 1}, {15, 1}}) {
    uint8_t q[16];
    memcpy(q, p, 16);
    q[bad.begin()[0]] = static_cast<uint8_t>(bad.begin()[1]);
    CHECK(!parseLight(q, 16, 19).valid);
  }
  p[8] = 19;
  CHECK(parseLight(p, 16, 19).command == 19);

  printf("remote action: OK\n");
}
