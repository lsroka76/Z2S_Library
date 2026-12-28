#pragma once

// Why the gateway restarted last time, and how many restarts were caused by
// a too low supply voltage or by a crash. In every build, also no_logs.

#include <stddef.h>
#include <esp_system.h>

// setup(), before Wi-Fi: counts this start. The counters are in NVS, not in
// RTC memory: they survive a power cut, and a new RTC variable would move
// z2s_rtc_dev_table (sensors offline once after the update).
void Z2S_restartInfoBegin();

// Sets both counters to 0, false = not saved
bool Z2S_restartInfoClear();

const char *Z2S_resetReasonText(esp_reset_reason_t reason);
bool Z2S_isCrashReset(esp_reset_reason_t reason);

// "power on", "BROWNOUT (supply voltage too low) | brownouts: 2, crashes: 1"
void Z2S_restartInfoText(char *buf, size_t size, bool html);
