/*
 * GeminiProtocolNcpLed.cpp - the C6 NCP's status LED
 *
 * The S3 sets the LED type, GPIO and flags with G_CMD_NCP_SET_BOARD (with
 * the antenna). The C6 keeps them in NVS, so the LED also works from boot,
 * before the link to the S3 is up. What it shows, highest priority first:
 *
 *   C6 firmware update          purple, fast blink (5 Hz)
 *   waiting for / lost the S3   red, double blink every 2 s
 *   new device joined           blue, 1 s
 *   network open (pairing)      green, 1 Hz blink
 *   device OTA (image chunks)   cyan, 2 Hz blink
 *   Zigbee traffic              white, 40 ms flash (GEMINI_C6_LED_FLAG_TRAFFIC)
 *   otherwise                   off
 *
 * A plain LED shows the same rhythms. "Lost the S3" needs the S3's
 * heartbeat (G_CMD_NCP_HEARTBEAT): it is only armed once one has arrived.
 *
 * Copied into the C6 NCP sketch with the other GeminiProtocol* files; empty
 * in every other build.
 */

#include "GeminiProtocol.h"

#if defined(USE_GEMINI_PROTOCOL_NCP)

#include <Preferences.h>
#include <Update.h>
#include <driver/gpio.h>
#include "esp_private/esp_gpio_reserve.h"
#include "ZigbeeCore.h"

#ifndef RGB_BRIGHTNESS
  #define RGB_BRIGHTNESS 64
#endif

#define NCP_LED_TICK_MS       20
#define NCP_LED_JOINED_MS     1000
#define NCP_LED_DEV_OTA_MS    5000
#define NCP_LED_FLASH_MS      40
#define NCP_LED_FLASH_GAP_MS  120

static const char NCP_LED_NVS_NS[] = "z2s_ncp_led";

enum : uint8_t {
  NCP_LED_OFF, NCP_LED_RED, NCP_LED_PURPLE, NCP_LED_BLUE, NCP_LED_GREEN,
  NCP_LED_CYAN, NCP_LED_WHITE
};

// --- LED in use (written by the LED task, read anywhere) --------------------
static volatile uint8_t s_type  = GEMINI_C6_LED_NONE;
static volatile int8_t  s_pin   = -1;
static volatile uint8_t s_flags = GEMINI_C6_LED_FLAG_TRAFFIC;

// --- settings from the S3, applied by the LED task --------------------------
static portMUX_TYPE s_cfg_lock    = portMUX_INITIALIZER_UNLOCKED;
static bool         s_cfg_pending = false;
static bool         s_cfg_save    = false;
static uint8_t      s_new_type    = GEMINI_C6_LED_NONE;
static int8_t       s_new_pin     = -1;
static uint8_t      s_new_flags   = GEMINI_C6_LED_FLAG_TRAFFIC;

// what NVS holds (LED task)
static uint8_t s_nvs_type  = 0xFF;
static int8_t  s_nvs_pin   = -1;
static uint8_t s_nvs_flags = 0xFF;

// --- events: millis() stamps, 0 = never -------------------------------------
static volatile bool     s_host_seen    = false;  // any frame from the S3
static volatile bool     s_hb_seen      = false;  // the S3 sends heartbeats
static volatile uint32_t s_last_host_ms = 0;
static volatile uint32_t s_joined_ms    = 0;
static volatile uint32_t s_dev_ota_ms   = 0;
static volatile uint32_t s_flash_ms     = 0;

static inline uint32_t stampNow() {
  const uint32_t t = millis();
  return t ? t : 1;
}

static inline bool within(uint32_t stamp, uint32_t now, uint32_t ms) {
  return (stamp != 0) && ((uint32_t)(now - stamp) < ms);
}

// The pattern - kept free of hardware so it can be checked off target
static uint8_t ncpLedPattern(uint32_t now, bool fw_update, bool host_waiting,
                             bool joined, bool network_open, bool dev_ota,
                             bool flash) {
  if (fw_update)
    return ((now % 200) < 100) ? NCP_LED_PURPLE : NCP_LED_OFF;
  if (host_waiting) {
    const uint32_t ph = now % 2000;
    return ((ph < 100) || ((ph >= 250) && (ph < 350))) ? NCP_LED_RED
                                                         : NCP_LED_OFF;
  }
  if (joined)
    return NCP_LED_BLUE;
  if (network_open)
    return ((now % 1000) < 500) ? NCP_LED_GREEN : NCP_LED_OFF;
  if (dev_ota)
    return ((now % 500) < 250) ? NCP_LED_CYAN : NCP_LED_OFF;
  if (flash)
    return NCP_LED_WHITE;
  return NCP_LED_OFF;
}

// A GPIO the LED may use: not the link, USB, BOOT, the antenna switch (unless
// "not a XIAO C6"), flash or a pin a driver holds. The LED's own pin stays
// allowed (RMT reserves it once an RGB LED has been written).
static bool ncpLedPinUsable(int pin, uint8_t antenna) {
  if ((pin < 0) || (pin >= GEMINI_C6_GPIO_COUNT) || (pin >= SOC_GPIO_PIN_COUNT) ||
      !GPIO_IS_VALID_OUTPUT_GPIO(pin))
    return false;
  if ((pin == GeminiBridge::getPinTx()) || (pin == GeminiBridge::getPinRx()))
    return false;
  if ((pin == GEMINI_C6_USB_DM_PIN) || (pin == GEMINI_C6_USB_DP_PIN) ||
      (pin == GEMINI_C6_BOOT_PIN))
    return false;
  if ((antenna != GEMINI_C6_ANT_NONE) &&
      ((pin == GEMINI_C6_RF_SWITCH_PWR_PIN) || (pin == GEMINI_C6_ANT_SELECT_PIN)))
    return false;
  if ((pin != s_pin) && esp_gpio_is_reserved(BIT64(pin)))
    return false;
  return true;
}

static void ledWrite(uint8_t color) {
  const uint8_t type = s_type;
  const int8_t  pin  = s_pin;

  if ((type == GEMINI_C6_LED_NONE) || (pin < 0)) return;

  if ((type == GEMINI_C6_LED_PLAIN_HIGH) || (type == GEMINI_C6_LED_PLAIN_LOW)) {
    const bool on = (color != NCP_LED_OFF);
    digitalWrite(pin, ((type == GEMINI_C6_LED_PLAIN_HIGH) == on) ? HIGH : LOW);
    return;
  }

  const uint8_t l = RGB_BRIGHTNESS;
  uint8_t r = 0, g = 0, b = 0;
  switch (color) {
    case NCP_LED_RED:    r = l;                 break;
    case NCP_LED_PURPLE: r = l;         b = l;  break;
    case NCP_LED_BLUE:                  b = l;  break;
    case NCP_LED_GREEN:          g = l;         break;
    case NCP_LED_CYAN:           g = l; b = l;  break;
    case NCP_LED_WHITE:  r = l;  g = l; b = l;  break;
    default:                                    break;
  }
  rgbLedWrite(pin, r, g, b);
}

static void ledRelease() {
  if ((s_type == GEMINI_C6_LED_NONE) || (s_pin < 0)) return;
  ledWrite(NCP_LED_OFF);
  pinMode(s_pin, INPUT);  // also detaches the RMT channel of an RGB LED
  s_type = GEMINI_C6_LED_NONE;
  s_pin  = -1;
}

static void ledAttach(uint8_t type, int8_t pin) {
  if ((type >= GEMINI_C6_LED_NONE) || (pin < 0)) {
    s_type = GEMINI_C6_LED_NONE;
    s_pin  = -1;
    return;
  }
  s_pin  = pin;
  s_type = type;
  if (type != GEMINI_C6_LED_RGB) pinMode(pin, OUTPUT);
  ledWrite(NCP_LED_OFF);
}

static void nvsSave(uint8_t type, int8_t pin, uint8_t flags) {
  if ((type == s_nvs_type) && (pin == s_nvs_pin) && (flags == s_nvs_flags))
    return;
  Preferences prefs;
  if (!prefs.begin(NCP_LED_NVS_NS, false)) return;
  prefs.putUChar("type", type);
  prefs.putChar("pin", pin);
  prefs.putUChar("flags", flags);
  prefs.end();
  s_nvs_type  = type;
  s_nvs_pin   = pin;
  s_nvs_flags = flags;
}

static void ncpLedTask(void *arg) {
  (void)arg;
  uint8_t shown = 0xFF;

  for (;;) {
    if (s_cfg_pending) {
      portENTER_CRITICAL(&s_cfg_lock);
      const uint8_t type  = s_new_type;
      const int8_t  pin   = s_new_pin;
      const uint8_t flags = s_new_flags;
      const bool    save  = s_cfg_save;
      s_cfg_pending = false;
      portEXIT_CRITICAL(&s_cfg_lock);

      s_flags = flags;
      if ((type != s_type) || (pin != s_pin)) {
        ledRelease();
        ledAttach(type, pin);
        shown = 0xFF;
      }
      if (save) nvsSave(type, pin, flags);
    }

    const uint32_t now = millis();
    const bool host_waiting =
      !s_host_seen ||
      (s_hb_seen && ((uint32_t)(now - s_last_host_ms) >= GEMINI_HOST_LOST_MS));

    const uint8_t color = ncpLedPattern(
      now, Update.isRunning(), host_waiting,
      within(s_joined_ms, now, NCP_LED_JOINED_MS), Zigbee.isNetworkOpen(),
      within(s_dev_ota_ms, now, NCP_LED_DEV_OTA_MS),
      (s_flags & GEMINI_C6_LED_FLAG_TRAFFIC) &&
        within(s_flash_ms, now, NCP_LED_FLASH_MS));

    if (color != shown) {
      ledWrite(color);
      shown = color;
    }
    vTaskDelay(pdMS_TO_TICKS(NCP_LED_TICK_MS));
  }
}

void ncpLedBegin() {
  uint8_t type  = GEMINI_C6_LED_RGB;
  int8_t  pin   = GEMINI_C6_LED_DEFAULT_PIN;
  uint8_t flags = GEMINI_C6_LED_FLAG_TRAFFIC;

  Preferences prefs;
  if (prefs.begin(NCP_LED_NVS_NS, false)) {
    if (prefs.isKey("type")) {
      type  = prefs.getUChar("type", type);
      pin   = prefs.getChar("pin", pin);
      flags = prefs.getUChar("flags", flags);
      s_nvs_type  = type;
      s_nvs_pin   = pin;
      s_nvs_flags = flags;
    }
    prefs.end();
  }

  // at boot GPIO3/14 drive the RF switch (U.FL) until the S3's settings come
  if ((type < GEMINI_C6_LED_NONE) &&
      !ncpLedPinUsable(pin, GEMINI_C6_ANT_EXTERNAL)) {
    log_w("C6 LED: GPIO%d can't be used - LED off", (int)pin);
    type = GEMINI_C6_LED_NONE;
  }
  s_flags = flags;
  ledAttach(type, pin);

  xTaskCreate(ncpLedTask, "ncp_led", 4096, nullptr, 1, nullptr);
}

bool ncpLedSetConfig(uint8_t type, int8_t pin, uint8_t flags, uint8_t antenna) {
  bool ok = true;

  if (type > GEMINI_C6_LED_NONE) {
    ok = false;
  } else if ((type != GEMINI_C6_LED_NONE) && !ncpLedPinUsable(pin, antenna)) {
    ok = false;
  }

  portENTER_CRITICAL(&s_cfg_lock);
  s_new_type    = (ok && (type != GEMINI_C6_LED_NONE)) ? type : GEMINI_C6_LED_NONE;
  s_new_pin     = (s_new_type != GEMINI_C6_LED_NONE) ? pin : -1;
  s_new_flags   = flags;
  s_cfg_save    = ok;  // a refused pin: LED off for now, NVS keeps the last good one
  s_cfg_pending = true;
  portEXIT_CRITICAL(&s_cfg_lock);

  if (ok)
    log_i("C6 LED: type %u, GPIO%d, flags 0x%02X", (unsigned)type, (int)pin,
          (unsigned)flags);
  else
    log_w("C6 LED: GPIO%d / type %u refused - LED off", (int)pin, (unsigned)type);
  return ok;
}

void ncpLedNoteHostFrame(uint8_t msg_type) {
  s_last_host_ms = stampNow();
  s_host_seen    = true;

  if (msg_type == G_CMD_NCP_HEARTBEAT) {
    s_hb_seen = true;
    return;
  }
  // commands for Zigbee devices (read/write/report/on-off/level/bind...)
  if ((msg_type >= G_CMD_QUERY_BASIC) && (msg_type < G_CMD_OTA_NOTIFY_START)) {
    if (!(s_flags & GEMINI_C6_LED_FLAG_TRAFFIC)) return;
    const uint32_t now = millis();
    if (!within(s_flash_ms, now, NCP_LED_FLASH_GAP_MS)) s_flash_ms = stampNow();
  }
}

void ncpLedNoteTx(uint8_t msg_type) {
  switch (msg_type) {
    case G_EVT_NEW_DEVICE_JOINED:
      s_joined_ms = stampNow();
      return;
    case G_EVT_OTA_CHUNK_REQ:
    case G_EVT_OTA_STATUS:
      s_dev_ota_ms = stampNow();
      return;
    default:
      break;
  }
  // reports and other device events forwarded to the S3
  if ((msg_type >= G_EVT_DEVICE_UPDATE) && (msg_type <= G_EVT_UPDATE_RSSI)) {
    if (!(s_flags & GEMINI_C6_LED_FLAG_TRAFFIC)) return;
    const uint32_t now = millis();
    if (!within(s_flash_ms, now, NCP_LED_FLASH_GAP_MS)) s_flash_ms = stampNow();
  }
}

#endif // USE_GEMINI_PROTOCOL_NCP
