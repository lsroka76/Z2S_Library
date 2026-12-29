#include "z2s_restart_info.h"

#include <Arduino.h>
#include <Preferences.h>

namespace {

constexpr const char NVS_NS[]        = "Z2S_restarts";
constexpr const char NVS_BROWNOUTS[] = "brownouts";
constexpr const char NVS_CRASHES[]   = "crashes";
constexpr const char NVS_CFG_REASON[] = "cfg_reason";
constexpr const char NVS_CFG_STARTS[] = "cfg_starts";

constexpr uint8_t CFG_SHOWN_STARTS = 10;

// Written in setup() and by CLEAR, read by the GUI and telnet
uint16_t s_brownouts = 0;
uint16_t s_crashes   = 0;
uint8_t  s_cfg_reason = 0;  // last config mode, 0 = none
uint8_t  s_cfg_starts = 0;  // starts since then, this one included

bool isBrownout(esp_reset_reason_t reason) {
  return (reason == ESP_RST_BROWNOUT) || (reason == ESP_RST_PWR_GLITCH);
}

}  // namespace

/*****************************************************************************/

static const char *configReasonText(uint8_t reason) {
  switch (reason) {
    case Z2S_CONFIG_REASON_SWITCH:
      return "\"Force config mode\" switch";
    case Z2S_CONFIG_REASON_SHORT_STARTS:
      return "4 starts in a row shorter than 10 s";
    case Z2S_CONFIG_REASON_BUTTON:       return "BOOT button";
    case Z2S_CONFIG_REASON_REQUEST:      return "requested by Supla or an action";
    case Z2S_CONFIG_REASON_DISPLAY:      return "requested on the display";
    case Z2S_CONFIG_REASON_DEVICE_TABLE: return "device table can't be read";
    default:                             return "other";
  }
}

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
  // read only: fails while nothing was ever written
  if (prefs.begin(NVS_NS, /*readOnly=*/true)) {
    s_brownouts = prefs.getUShort(NVS_BROWNOUTS, 0);
    s_crashes   = prefs.getUShort(NVS_CRASHES, 0);
    s_cfg_reason = prefs.getUChar(NVS_CFG_REASON, 0);
    s_cfg_starts = prefs.getUChar(NVS_CFG_STARTS, 0);
    prefs.end();
  }
  if (s_cfg_reason && prefs.begin(NVS_NS, false)) {
    if (++s_cfg_starts > CFG_SHOWN_STARTS) {
      s_cfg_reason = 0;
      prefs.remove(NVS_CFG_REASON);
      prefs.remove(NVS_CFG_STARTS);
    } else {
      prefs.putUChar(NVS_CFG_STARTS, s_cfg_starts);
    }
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

  if (!s_brownouts && !s_crashes && !s_cfg_reason) return true;
  Preferences prefs;
  if (!prefs.begin(NVS_NS, false)) return false;
  const bool cleared = prefs.clear();
  prefs.end();
  if (cleared) {
    s_brownouts = s_crashes = 0;
    s_cfg_reason = 0;
  }
  return cleared;
}

bool Z2S_configModeStarted(uint8_t reason) {

  if (reason == Z2S_CONFIG_REASON_NO_SETTINGS) return true;
  // read by Z2S_restartInfoBegin(): 1 = the previous start was in config mode
  const bool again = (reason == Z2S_CONFIG_REASON_DEVICE_TABLE) &&
                     (s_cfg_reason == reason) && (s_cfg_starts == 1);
  s_cfg_reason = reason;
  s_cfg_starts = 0;
  Preferences prefs;
  if (prefs.begin(NVS_NS, false)) {
    prefs.putUChar(NVS_CFG_REASON, s_cfg_reason);
    prefs.putUChar(NVS_CFG_STARTS, s_cfg_starts);
    prefs.end();
  }
  return !again;
}

bool Z2S_configModeText(char *buf, size_t size) {

  if (!s_cfg_reason || !s_cfg_starts) return false;
  snprintf(buf, size, "%s (%u %s ago)", configReasonText(s_cfg_reason),
           s_cfg_starts, s_cfg_starts == 1 ? "restart" : "restarts");
  return true;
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
