// ============================================================================
// Z2S TFT - gateway glue (setup / loop / Zigbee events / web uploads)
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY) && !defined(TFT_HOST_SIM)

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <esp_heap_caps.h>

#include "tft_gateway.h"
#include "tft_driver.h"
#include "tft_z2s_bridge.h"

// A layout uploaded by the web editor waits here (PSRAM) until loopTask
// stores it, so the LittleFS write never runs on the async_tcp task.
static TftConfigFile*  s_pending      = nullptr;
static volatile bool   s_pending_flag = false;
static portMUX_TYPE    s_pending_mux  = portMUX_INITIALIZER_UNLOCKED;

// Commands per loop() pass: the queue holds 12, a burst of taps drains in a
// few passes without stalling SuplaDevice.iterate()
static constexpr uint8_t TFT_CMDS_PER_LOOP = 4;

void tftGatewaySetup() {
  if (!s_pending) {
    s_pending = static_cast<TftConfigFile*>(
        heap_caps_malloc(sizeof(TftConfigFile), MALLOC_CAP_SPIRAM));
  }

  tftConfigLoad();

  TftDisplaySettings d;
  tftConfigCopyDisplayOut(d);
  if (!tftDriverBegin(d.rotation, d.active_brightness)) {
    log_e("[TFT] display not started - gateway runs without it");
  }
}

bool tftGatewayDisplayRunning() {
  return tftDriverIsRunning();
}

void tftGatewayLoop() {
  TftUiCommand cmd;
  for (uint8_t i = 0; i < TFT_CMDS_PER_LOOP && tftPopCommand(cmd); i++) {
    tftBridgeExecute(cmd);
  }

  if (s_pending_flag && s_pending) {
    static TftConfigFile local;   // 1.3 KB, BSS: keep it off the loop stack
    portENTER_CRITICAL(&s_pending_mux);
    memcpy(&local, s_pending, sizeof(local));
    s_pending_flag = false;
    portEXIT_CRITICAL(&s_pending_mux);

    if (tftConfigCommit(local)) {
      log_i("[TFT] new layout stored");
    } else {
      log_e("[TFT] storing the new layout failed");
    }
  }
}

void tftGatewayOnNetworkOpen(uint8_t permit_duration_s) {
  tftBridgeOnNetworkOpen(permit_duration_s);
  if (permit_duration_s) tftRequestWake();
}

bool tftGatewaySubmitConfig(const TftConfigFile& cfg) {
  if (!s_pending) return false;
  TftConfigFile* tmp = static_cast<TftConfigFile*>(
      heap_caps_malloc(sizeof(TftConfigFile), MALLOC_CAP_SPIRAM));
  if (!tmp) return false;
  memcpy(tmp, &cfg, sizeof(*tmp));
  const bool ok = tftConfigSanitize(*tmp);
  if (ok) {
    portENTER_CRITICAL(&s_pending_mux);
    memcpy(s_pending, tmp, sizeof(*tmp));
    s_pending_flag = true;
    portEXIT_CRITICAL(&s_pending_mux);
  }
  heap_caps_free(tmp);
  return ok;
}

#endif  // USE_TFT_DISPLAY && !TFT_HOST_SIM
