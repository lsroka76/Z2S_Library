#pragma once

// ============================================================================
// Z2S TFT - web layout editor
//
//   GET  /tft               editor page (gzip, tft_web_assets.h)
//   GET  /api/tft/config    TftConfigFile, 2568 B little-endian
//   POST /api/tft/config    same, stored by loopTask (tftGatewayLoop)
//   GET  /api/tft/images    {"images":[{"slot","name","w","h","alpha","packed"}...], limits, state}
//                           packed = bytes of the zlib stream, 0 = not compressed
//   GET  /api/tft/image     ?slot=N: as stored (pixels or zlib stream), see tft_images.h
//   POST /api/tft/image     ?name=&w=&h=&alpha=0|1[&packed=1], body = the pixels,
//                           with packed=1 as a zlib stream
//   POST /api/tft/image_delete  ?slot=N
//   GET  /api/tft/channels  {"channels":[{"ch","name","kind","dev"}...]}
//   GET  /api/tft/gateways  {"key","gateways":[{"host","trouble","used"} x 4]}
//   POST /api/tft/gateways  ?g1=name&g2=...&g3=...&g4=...
//   GET  /api/tft/remote    ?gw=1..4[&start=1]: channels of that gateway
//                           {"state":1 loading, 2 ready, 3 failed,"channels":[...]}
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
