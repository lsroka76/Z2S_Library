#pragma once

// "Gateway Link" panel on the Gateway tab: shared key, state, old TCP commands

#include <cstdint>

void Z2S_buildLinkWebGUI(uint16_t tab);

// loop(): refreshes the panel once a second
void Z2S_loopLinkWebGUI(bool force = false);
