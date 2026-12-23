#pragma once

// ============================================================================
// Z2S TFT - the only header the gateway sketch includes.
//
// Every function is an empty inline stub unless USE_TFT_DISPLAY is defined,
// so the hooks in Z2S_Gateway.ino / z2s_web_gui.cpp may stay unguarded.
// They are guarded anyway, to make the hook points easy to find:
//
//   #if defined(USE_TFT_DISPLAY)
//   #include "src/tft/tft_gateway.h"
//   #endif
// ============================================================================

#include <stdint.h>
#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

// setup(), after SuplaDevice.begin() and the Lua engine:
// loads tft_cfg_v1.z2s and starts the display task on core 1. In config mode the
// display shows only how to reach the configuration page.
void tftGatewaySetup(bool config_mode);

// loop(), loopTask: runs the commands queued by the touch UI and commits a
// layout uploaded by the web editor.
void tftGatewayLoop();

// Z2S_onOpenNetwork(): permit-join countdown and backlight wake
void tftGatewayOnNetworkOpen(uint8_t permit_duration_s);

// Web editor (async_tcp task): validates and queues a new layout for
// tftGatewayLoop(). Returns false if magic / version do not match.
bool tftGatewaySubmitConfig(const TftConfigFile& cfg);

bool tftGatewayDisplayRunning();

#else

inline void tftGatewaySetup(bool) {}
inline void tftGatewayLoop() {}
inline void tftGatewayOnNetworkOpen(uint8_t) {}
inline bool tftGatewayDisplayRunning() { return false; }

#endif  // USE_TFT_DISPLAY
