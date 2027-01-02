#pragma once

// Plain copy of a channel's state, for the display (src/tft) and for other
// gateways that show our channels on theirs (z2s_share.cpp). In every build.

#include <stddef.h>
#include <stdint.h>

enum TftChKind : uint8_t {
  TFT_CK_NONE = 0,     // channel does not exist
  TFT_CK_RELAY,        // on/off relay, virtual relay, remote relay
  TFT_CK_VALVE,        // on = open
  TFT_CK_BINARY,       // on = active (raw Supla value)
  TFT_CK_THERMOMETER,  // v0 = °C
  TFT_CK_TEMP_HUMI,    // v0 = °C, v1 = %RH
  TFT_CK_PRESSURE,     // v0 = hPa
  TFT_CK_GPM,          // v0 = value, unit_before / unit_after / precision
  TFT_CK_DIMMER,       // v0 = brightness %
  TFT_CK_RGB,          // v0 = colour brightness %
  TFT_CK_DIMMER_RGB,   // v0 = white brightness %, v1 = colour brightness %
  TFT_CK_SHUTTER,      // v0 = closing % (0 = open, 100 = closed)
  TFT_CK_HVAC,         // v0 = room °C, v1 = heat setpoint, v2 = cool setpoint,
                       // v3 = valve opening % (only valves that report it)
  TFT_CK_EM,           // v0 = W (all phases), v1 = A, v2 = V (phase 1), v3 = kWh
  TFT_CK_LOGIC,        // logic gate (no Supla channel): on = last result
  TFT_CK_OTHER         // anything else: shown by name only
};

// Presentation hint from the Supla channel function
enum TftChStyle : uint8_t {
  TFT_STYLE_GENERIC = 0,
  TFT_STYLE_LIGHT,     // light switch relay
  TFT_STYLE_POWER,     // power switch relay
  TFT_STYLE_OPENING,   // door / window / gate / garage / roof window sensor (raw on = closed)
  TFT_STYLE_FLOOD,     // flood / leak sensor
  TFT_STYLE_MOTION     // motion / occupancy / presence
};

enum TftChCtl : uint8_t { TFT_CTL_NONE = 0, TFT_CTL_LINEAR, TFT_CTL_PID };

static constexpr size_t TFT_NAME_LEN = 40;   // channel / device names (UTF-8)
static constexpr size_t TFT_UNIT_LEN = 15;   // SUPLA_GENERAL_PURPOSE_UNIT_SIZE

struct TftChSnap {
  uint8_t ch          = 0xFF;
  uint8_t kind        = TFT_CK_NONE;
  uint8_t style       = TFT_STYLE_GENERIC;
  bool    online      = false;
  bool    on          = false;     // relay ON, valve open, binary active, light lit, HVAC not off
  bool    readonly    = false;     // HVAC following a master thermostat, sensors
  bool    gate        = false;     // gate, garage door or door lock: not for scenes; not sent to other gateways
  bool    view_only   = false;     // remote SUPLA channel that can't be controlled; not sent to other gateways
  uint8_t battery     = 0xFF;      // 0..100, 0xFF = unknown / mains
  int8_t  rssi        = 0;         // dBm, 0 = unknown
  uint8_t v_valid     = 0;         // bit i = v[i] holds a number
  float   v[4]        = {0, 0, 0, 0};
  // HVAC
  uint8_t hvac_mode   = 0;         // SUPLA_HVAC_MODE_*
  bool    hvac_heating  = false;
  bool    hvac_cooling  = false;
  bool    hvac_schedule = false;
  bool    valve_wait    = false;   // reports its opening, but hasn't yet; not sent to other gateways
  int16_t hvac_min    = 500;       // 0.01 °C
  int16_t hvac_max    = 3000;
  // General purpose measurement
  uint8_t precision   = 1;
  char    unit_before[TFT_UNIT_LEN + 1] = {};
  char    unit_after[TFT_UNIT_LEN + 1]  = {};

  // Calculated GPM controller. Not sent to other gateways.
  uint8_t ctl         = TFT_CTL_NONE;
  bool    ctl_on      = false;     // it drives its output; false = MANUAL or off
  bool    ctl_cool    = false;     // negative Kp: more output when too warm
  uint8_t ctl_src     = 0xFF;      // channel numbers, 0xFF = none
  uint8_t ctl_dst     = 0xFF;
  uint16_t ctl_left   = 0;         // minutes until MANUAL ends by itself, 0 = never
  float   ctl_set     = 0;         // PI / PID setpoint, unless the source is a thermostat

  // Lights
  bool     can_color  = false;
  bool     can_white  = false;
  uint8_t  cct        = 0xFF;      // white temperature 0 = warm..100 = cool, 0xFF = it has none
  uint32_t rgb        = 0;         // 0xRRGGBB at full brightness, 0 = never set

  bool has(uint8_t i) const { return (i < 4) && (v_valid & (1U << i)); }
};

// Any task. Both take SuplaDevice's TimerAccessMutex: don't call them with it
// held (onTimer / onFastTimer).

// false = no such channel (kind TFT_CK_NONE)
bool Z2S_readChannelSnap(uint8_t ch, TftChSnap& out);
bool Z2S_channelSnapName(uint8_t ch, char* buf, size_t buf_size);

// Channel numbers in table order, all (device_index < 0) or one device's
uint16_t Z2S_channelCount(int16_t device_index);
uint8_t  Z2S_listChannels(int16_t device_index, uint16_t first, uint8_t* out, uint8_t max);

// Copies at most dst_size - 1 bytes, never half a UTF-8 character
void Z2S_copyUtf8(char* dst, size_t dst_size, const char* src);
