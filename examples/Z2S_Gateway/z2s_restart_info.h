#pragma once

// Why the gateway restarted last time, and how many restarts were caused by
// a too low supply voltage or by a crash. In every build, also no_logs.

#include <stddef.h>
#include <stdint.h>
#include <esp_system.h>

// setup(), before Wi-Fi: counts this start. The counters are in NVS, not in
// RTC memory: they survive a power cut, and a new RTC variable would move
// z2s_rtc_dev_table (sensors offline once after the update).
void Z2S_restartInfoBegin();

// Sets both counters to 0 and forgets the last config mode, false = not saved
bool Z2S_restartInfoClear();

const char *Z2S_resetReasonText(esp_reset_reason_t reason);
bool Z2S_isCrashReset(esp_reset_reason_t reason);

// "power on", "BROWNOUT (supply voltage too low) | brownouts: 2, crashes: 1"
void Z2S_restartInfoText(char *buf, size_t size, bool html);

// Why the gateway went to config mode. Also the value of the
// Z2S_FORCE_CONFIG_ON_START setting: any value but 0 = config mode on the next
// start, 1 = the GUI switch.
enum Z2S_ConfigReason : uint8_t {
  Z2S_CONFIG_REASON_NONE         = 0,
  Z2S_CONFIG_REASON_SWITCH       = 1,
  Z2S_CONFIG_REASON_SHORT_STARTS = 2,
  Z2S_CONFIG_REASON_BUTTON       = 3,
  Z2S_CONFIG_REASON_REQUEST      = 4,
  Z2S_CONFIG_REASON_DISPLAY      = 5,
  Z2S_CONFIG_REASON_NO_SETTINGS  = 6,  // a new gateway, not remembered
  Z2S_CONFIG_REASON_DEVICE_TABLE = 7,
};

// setup(): this start goes to config mode. The reason is kept in NVS and shown
// for the next 10 starts.
// Returns false when the start just before this one went there for the same
// lasting reason (the device table can't be read): a restart doesn't help.
bool Z2S_configModeStarted(uint8_t reason);

// "4 starts in a row shorter than 10 s (1 restart ago)", false = nothing to show
bool Z2S_configModeText(char *buf, size_t size);
