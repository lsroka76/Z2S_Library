#pragma once

// Config mode ends by itself: a gateway that has its Wi-Fi and Supla settings
// restarts when nobody uses the config mode page or the display. So a gateway
// that got there by accident (e.g. a few short power cuts) comes back online.
// Without these settings it waits, as a new gateway does.

#include <stdint.h>

class WebServer;

// Not used at all / after the last use of the page or the display
constexpr uint32_t Z2S_CONFIG_EXIT_UNUSED_MS = 5UL * 60 * 1000;
constexpr uint32_t Z2S_CONFIG_EXIT_IDLE_MS   = 15UL * 60 * 1000;

// Config mode starts; every request to this server counts as use
void Z2S_configExitBegin(WebServer *server);

// The page was requested or the display touched, any task
void Z2S_configExitNoteUse();

// loop(): true once, when it is time to restart
bool Z2S_configExitDue();
