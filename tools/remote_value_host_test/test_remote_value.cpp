// Host test for src/Z2S_control/Z2S_remote_value.h
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include "../../src/Z2S_control/Z2S_remote_value.h"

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

template <typename T>
static Snapshot with(uint32_t type, T first) {
  Snapshot s = raw(type, {});
  memcpy(s.value, &first, sizeof(first));
  return s;
}

static Snapshot tempHumi(int32_t t, int32_t h, uint32_t type = T_TEMP_HUMI) {
  Snapshot s = with(type, t);
  memcpy(s.value + 4, &h, 4);
  return s;
}

static bool isBool(Value v, bool b) { return v.kind == Value::BOOL && v.v == b; }
static bool isInt(Value v, int i) { return v.kind == Value::INT && v.v == i; }
static bool isNum(Value v, double d) {
  return v.kind == Value::NUMBER && fabs(v.v - d) < 1e-6;
}

int main() {
  // no value: never 0
  Snapshot off = with(T_THERMOMETER, 21.5);
  off.available = false;
  CHECK(!read(off));
  Snapshot none = with(T_THERMOMETER, 21.5);
  none.function = 0;
  CHECK(!read(none));
  CHECK(!read(Snapshot()));
  CHECK(!read(raw(4711, {1})));

  CHECK(isNum(read(with(T_THERMOMETER, 21.5)), 21.5));
  CHECK(isNum(read(with(T_THERMOMETER, 0.0)), 0));
  CHECK(!read(with(T_THERMOMETER, -275.0)));
  CHECK(!read(with(T_THERMOMETER, (double)NAN)));

  CHECK(isNum(read(tempHumi(-5250, 61000)), -5.25));
  CHECK(isNum(read(tempHumi(-5250, 61000), "humi"), 61));
  CHECK(isNum(read(tempHumi(-5250, 61000), "humidity"), 61));
  CHECK(!read(tempHumi(-275000, -1000)));
  CHECK(!read(tempHumi(-275000, -1000), "humi"));
  CHECK(isNum(read(tempHumi(-275000, 40000, T_HUMIDITY)), 40));

  CHECK(isBool(read(raw(T_BINARY, {1})), true));
  CHECK(isBool(read(raw(T_RELAY, {1}, 130)), true));
  CHECK(isBool(read(raw(T_RELAY, {0}, 130)), false));
  CHECK(isInt(read(raw(T_RELAY, {100}, 110)), 100));
  CHECK(isInt(read(raw(T_RELAY, {0}, 900)), 0));
  CHECK(!read(raw(T_RELAY, {-1}, 110)));      // not calibrated
  CHECK(isBool(read(raw(T_VALVE, {0})), true));
  CHECK(isBool(read(raw(T_VALVE, {1}), "closed"), true));

  CHECK(isNum(read(with(T_PRESSURE, 1013.2)), 1013.2));
  CHECK(!read(with(T_PRESSURE, -1.0)));
  CHECK(isNum(read(with(T_GPM, -12.5)), -12.5));
  CHECK(!read(with(T_GPM, (double)NAN)));
  CHECK(!read(raw(T_CONTAINER, {0})));
  CHECK(isInt(read(raw(T_CONTAINER, {1})), 0));
  CHECK(isInt(read(raw(T_CONTAINER, {101})), 100));

  Snapshot light = raw(T_DIMMER_RGB, {40, 70, 1, 2, 3, 0, 0, 55});
  CHECK(isInt(read(light), 40));
  CHECK(isInt(read(light, "color"), 70));
  CHECK(isInt(read(light, "r"), 3));
  CHECK(isInt(read(light, "g"), 2));
  CHECK(isInt(read(light, "b"), 1));
  CHECK(isInt(read(light, "cct"), 55));
  light.type = T_RGB;
  CHECK(isInt(read(light), 70));
  light.type = T_DIMMER;
  CHECK(isInt(read(light), 40));

  // heat, 21.50, no cooling setpoint, heating now
  Snapshot hvac = raw(T_HVAC, {1, 2, 0x66, 0x08, 0, 0, 0x05, 0});
  CHECK(isNum(read(hvac), 21.5));
  CHECK(!read(hvac, "cool"));
  CHECK(!read(hvac, "temperature"));
  CHECK(isInt(read(hvac, "mode"), 2));
  CHECK(isBool(read(hvac, "heating"), true));
  CHECK(isBool(read(hvac, "cooling"), false));

  Snapshot em = raw(T_EM, {0, 0x39, 0x30, 0, 0});
  CHECK(!read(em));
  CHECK(isNum(read(em, "energy"), 123.45));
  CHECK(isNum(read(with(T_COUNTER, (uint64_t)5000000000ULL)), 5e9));

  Climate c = readClimate(tempHumi(21456, 45678));
  CHECK(c.temperature == 2146 && c.humidity == 4568);
  c = readClimate(tempHumi(-5250, -1000));          // no humidity
  CHECK(c.temperature == -525 && c.humidity == Climate::NO_HUMIDITY);
  c = readClimate(tempHumi(0, 50000, T_HUMIDITY));  // humidity only
  CHECK(c.temperature == Climate::NO_TEMPERATURE && c.humidity == 5000);
  c = readClimate(with(T_THERMOMETER, -3.21));
  CHECK(c.temperature == -321 && c.humidity == Climate::NO_HUMIDITY);
  CHECK(readClimate(with(T_THERMOMETER, 400.0)).empty());
  CHECK(readClimate(with(T_THERMOMETER, -275.0)).empty());
  CHECK(readClimate(with(T_GPM, 21.5)).empty());
  CHECK(readClimate(hvac).empty());
  CHECK(readClimate(raw(T_RELAY, {1})).empty());
  Snapshot offline = tempHumi(21456, 45678);
  offline.available = false;
  CHECK(readClimate(offline).empty());
  CHECK(readClimate(offline) == Climate());

  printf("remote channel values: OK\n");
}
