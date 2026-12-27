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

  // values of lights
  auto lightSet = [](const Snapshot& s, Op op, int32_t a, int16_t b = 0) {
    const Command c = makeCommand(s, op, false, a, b);
    if (!c.id) return LightCommand();
    CHECK(c.id == A_SET_RGBW && c.length == 16);
    const LightCommand l = parseLight(c.params, c.length, 19);
    CHECK(l.valid && l.on_off == -1);
    return l;
  };
  const Snapshot white  = raw(T_DIMMER, {40, 0, 0, 0, 0, 0, 0, 30});
  const Snapshot colour = raw(T_DIMMER_RGB, {0, 50, 1, 2, 3, 0, 0, 30});
  const Snapshot rgb    = raw(T_RGB, {0, 0});
  CHECK(lightSet(white, OP_BRIGHTNESS, 70).brightness == 70);
  CHECK(lightSet(white, OP_BRIGHTNESS, 700).brightness == 100);
  CHECK(lightSet(white, OP_BRIGHTNESS_BY, 10).brightness == 50);
  CHECK(lightSet(white, OP_BRIGHTNESS_BY, -60).brightness == 0);
  CHECK(lightSet(white, OP_ACTIVE_BRIGHTNESS_BY, 5).brightness == 45);
  CHECK(!lightSet(white, OP_COLOR_BRIGHTNESS, 5).valid);
  CHECK(!lightSet(white, OP_RGB, 0x010203).valid);
  CHECK(!lightSet(rgb, OP_BRIGHTNESS, 5).valid && !lightSet(rgb, OP_CCT, 5).valid);
  CHECK(!lightSet(white, OP_POSITION, 5).valid);
  LightCommand v = lightSet(colour, OP_ACTIVE_BRIGHTNESS_BY, -5);
  CHECK(v.color_brightness == 45 && v.brightness == -1);
  v = lightSet(white, OP_CCT_BY, -10);
  CHECK(v.white_temp == 20 && v.command == 19 && v.brightness == -1);
  v = lightSet(colour, OP_RGB, 0xFF8001);
  CHECK(v.red == 255 && v.green == 128 && v.blue == 1);
  CHECK(v.color_brightness == -1);                       // on: keeps it
  CHECK(lightSet(rgb, OP_RGB, 0xFF, 20).color_brightness == 20);
  CHECK(lightSet(rgb, OP_RGB, 0xFF).color_brightness == 100);
  CHECK(!lightSet(rgb, OP_RGB, 0).valid);

  // shutter position
  Command p51 = makeCommand(shutter, OP_POSITION, false, 100);
  CHECK(p51.id == 51 && p51.length == 16 && p51.params[0] == 100);
  CHECK(p51.params[1] == 0 && p51.params[2] == 0xFF && p51.params[3] == 0);
  CHECK(!makeCommand(relay, OP_POSITION, false, 50).id);
  CHECK(!makeCommand(relay, OP_BRIGHTNESS, false, 50).id);

  // thermostat: on, mode, 21.00, 25.00, flags
  auto hvac = [](int mode, int flags) {
    return raw(T_HVAC, {1, mode, 0x34, 0x08, 0xC4, 0x09, flags, 0});
  };
  auto temp = [](const Command& c, size_t i) {
    return static_cast<int16_t>(c.params[i] | c.params[i + 1] << 8);
  };
  Command h = makeCommand(hvac(2, 1), OP_SETPOINT, false, 2250, NO_TEMP);
  CHECK(h.id == 230 && h.length == 11 && h.params[4] == 0);
  CHECK(temp(h, 5) == 2250 && temp(h, 7) == 0 && h.params[9] == 1);
  CHECK(h.params[0] == 0 && h.params[10] == 0);
  h = makeCommand(hvac(4, 3), OP_SETPOINT, false, NO_TEMP, 2600);
  CHECK(temp(h, 5) == 2100 && temp(h, 7) == 2600 && h.params[9] == 3);
  h = makeCommand(hvac(4, 3), OP_SETPOINT_BY, false, -50);
  CHECK(temp(h, 5) == 2050 && temp(h, 7) == 2450 && h.params[9] == 3);
  h = makeCommand(hvac(2, 1), OP_SETPOINT, false, -500, NO_TEMP);
  CHECK(temp(h, 5) == -500);
  CHECK(!makeCommand(hvac(2, 0), OP_SETPOINT_BY, false, 50).id);
  CHECK(!makeCommand(hvac(2, 0), OP_SETPOINT, false, NO_TEMP, NO_TEMP).id);
  CHECK(!makeCommand(hvac(1, 1), OP_SETPOINT_KEEP_OFF, false, 2000, NO_TEMP).id);
  CHECK(makeCommand(hvac(2, 1), OP_SETPOINT_KEEP_OFF, false, 2000, NO_TEMP).id);
  CHECK(makeCommand(hvac(1, 1), OP_SETPOINT, false, 2000, NO_TEMP).id);
  CHECK(makeCommand(hvac(2, 1), OP_MANUAL, false).params[4] == 10);
  CHECK(makeCommand(hvac(2, 1), OP_TOGGLE_SCHEDULE, false).params[4] == 9);
  CHECK(makeCommand(hvac(2, 17), OP_TOGGLE_SCHEDULE, false).params[4] == 10);

  // steps in a row, before a report
  Snapshot next = white;
  for (int i = 0; i < 3; i++)
    applyCommand(next, makeCommand(next, OP_BRIGHTNESS_BY, false, 10));
  CHECK(next.value[0] == 70 && next.value[7] == 30);
  next = hvac(2, 1);
  for (int i = 0; i < 3; i++)
    applyCommand(next, makeCommand(next, OP_SETPOINT_BY, false, 50));
  CHECK(load<int16_t>(next, 2) == 2250);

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
