#pragma once

// Our channels on the display of another gateway, over the gateway link
// (protocol: z2s_share_core.h). In every build; memory is taken only while a
// display asks for channels. The display's side is src/tft/tft_remote.cpp.
//
// Everything runs in loop(), called by z2s_remote_link.cpp.

#include <cstddef>
#include <cstdint>
#include "z2s_link_core.h"

bool Z2S_isShareCommand(const uint8_t *data, size_t len);
bool Z2S_isShareId(uint16_t id);

z2s_link::Status Z2S_shareReceived(uint32_t ip, const uint8_t *data, size_t len);
void Z2S_shareFinished(uint16_t id, z2s_link::Result r);
void Z2S_shareLoop();
