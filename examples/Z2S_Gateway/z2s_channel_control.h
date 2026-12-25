#pragma once

// What a tap on the display does to a channel, for our own display (src/tft)
// and for the display of another gateway (z2s_share.cpp). In every build.
//
// loop() only: the same element calls as the Lua bridge. false = not possible
// with this channel.

#include <stdint.h>

bool Z2S_channelToggle(uint8_t ch);
bool Z2S_channelSetValue(uint8_t ch, int32_t pct, bool colour);   // lights, roller shutters
bool Z2S_channelSetColour(uint8_t ch, uint32_t rgb);              // Zigbee lights, 0xRRGGBB
bool Z2S_channelSetWhite(uint8_t ch, int32_t pct, int cct);      // cct 0 = warm..100, -1 = none
bool Z2S_channelStop(uint8_t ch);                                 // roller shutters
bool Z2S_channelSetHvacTemp(uint8_t ch, int32_t temp);            // heating, 0.01 degrees
bool Z2S_channelSetHvacMode(uint8_t ch, int32_t mode);            // SUPLA_HVAC_MODE_*

// Calculated GPM controllers (linear map, PI, PID). Not for other gateways.
bool Z2S_isController(uint8_t ch);
bool Z2S_controllerAuto(uint8_t ch);                              // it drives its output
bool Z2S_controllerManual(uint8_t ch, uint16_t minutes);          // it lets go, 0 = for good
bool Z2S_controllerSetpoint(uint8_t ch, int32_t temp);            // PI / PID, 0.01 degrees
