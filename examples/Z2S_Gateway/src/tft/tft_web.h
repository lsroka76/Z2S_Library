#pragma once

// ============================================================================
// Z2S TFT - web layout editor
//
//   GET  /tft               editor page (gzip, tft_web_assets.h)
//   GET  /api/tft/config    TftConfigFile, 2568 B little-endian
//   POST /api/tft/config    same, stored by loopTask (tftGatewayLoop)
//   GET  /api/tft/images    {"images":[{"slot","name","w","h","alpha"}...], limits, state}
//   GET  /api/tft/image     ?slot=N: its pixels, see tft_images.h
//   POST /api/tft/image     ?name=&w=&h=&alpha=0|1, body = the pixels
//   POST /api/tft/image_delete  ?slot=N
//   GET  /api/tft/channels  {"channels":[{"ch","name","kind","dev"}...]}
//
// plus a "TFT Display" tab in the ESPUI control panel that embeds /tft.
// Like the Lua endpoints, these routes have no authentication.
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

// z2s_web_gui.cpp, Z2S_buildWebGUI(): adds the ESPUI tab (once)
void tftWebBuildTab();

// z2s_web_gui.cpp, Z2S_startWebGUI() after ESPUI.begin(): registers routes (once)
void tftWebRegisterRoutes();

#else

inline void tftWebBuildTab() {}
inline void tftWebRegisterRoutes() {}

#endif  // USE_TFT_DISPLAY
