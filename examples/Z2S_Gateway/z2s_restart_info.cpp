#include "z2s_restart_info.h"

#include <Arduino.h>
#include <Preferences.h>

namespace {

constexpr const char NVS_NS[]        = "Z2S_restarts";
constexpr const char NVS_BROWNOUTS[] = "brownouts";
constexpr const char NVS_CRASHES[]   = "crashes";

// Written in setup() and by CLEAR, read by the GUI and telnet
uint16_t s_brownouts = 0;
uint16_t s_crashes   = 0;

bool isBrownout(esp_reset_reason_t reason) {
  return (reason == ESP_RST_BROWNOUT) || (reason == ESP_RST_PWR_GLITCH);
}

}  // namespace

/*****************************************************************************/

const char *Z2S_resetReasonText(esp_reset_reason_t reason) {
  switch (reason) {
    case ESP_RST_POWERON:    return "power on";
    case ESP_RST_EXT:        return "reset pin";
    case ESP_RST_SW:         return "software restart";
    case ESP_RST_PANIC:
    case ESP_RST_CPU_LOCKUP: return "CRASH (panic)";
    case ESP_RST_INT_WDT:    return "CRASH (interrupt watchdog)";
    case ESP_RST_TASK_WDT:   return "CRASH (task watchdog)";
    case ESP_RST_WDT:        return "CRASH (watchdog)";
    case ESP_RST_BROWNOUT:
    case ESP_RST_PWR_GLITCH: return "BROWNOUT (supply voltage too low)";
    case ESP_RST_USB:        return "USB";
    default:                 return "other";
  }
}

bool Z2S_isCrashReset(esp_reset_reason_t reason) {
  return (reason == ESP_RST_PANIC) || (reason == ESP_RST_INT_WDT) ||
         (reason == ESP_RST_TASK_WDT) || (reason == ESP_RST_WDT) ||
         (reason == ESP_RST_CPU_LOCKUP);
}

/*****************************************************************************/

void Z2S_restartInfoBegin() {

  const esp_reset_reason_t reason = esp_reset_reason();
  const bool brownout = isBrownout(reason);
  const bool crash    = Z2S_isCrashReset(reason);

  Preferences prefs;
  // read only: fails until the first brownout or crash, nothing to read then
  if (prefs.begin(NVS_NS, /*readOnly=*/true)) {
    s_brownouts = prefs.getUShort(NVS_BROWNOUTS, 0);
    s_crashes   = prefs.getUShort(NVS_CRASHES, 0);
    prefs.end();
  }
  if (!brownout && !crash) return;

  uint16_t &counter = brownout ? s_brownouts : s_crashes;
  if (counter == UINT16_MAX) return;
  counter++;
  if (prefs.begin(NVS_NS, false)) {
    prefs.putUShort(brownout ? NVS_BROWNOUTS : NVS_CRASHES, counter);
    prefs.end();
  }
}

bool Z2S_restartInfoClear() {

  if (!s_brownouts && !s_crashes) return true;
  Preferences prefs;
  if (!prefs.begin(NVS_NS, false)) return false;
  const bool cleared = prefs.clear();
  prefs.end();
  if (cleared) s_brownouts = s_crashes = 0;
  return cleared;
}

void Z2S_restartInfoText(char *buf, size_t size, bool html) {

  const esp_reset_reason_t reason = esp_reset_reason();
  const bool warn = html && isBrownout(reason);

  const int len = snprintf(buf, size, "%s%s%s",
                           warn ? "<span style='color:#fb923c'><b>" : "",
                           Z2S_resetReasonText(reason),
                           warn ? "</b></span>" : "");
  if ((s_brownouts || s_crashes) && (len > 0) && ((size_t)len < size))
    snprintf(buf + len, size - len, " %s brownouts: %u, crashes: %u",
             html ? "<b>|</b>" : "|", s_brownouts, s_crashes);
}
