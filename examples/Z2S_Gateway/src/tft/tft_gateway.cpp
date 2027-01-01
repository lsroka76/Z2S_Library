// ============================================================================
// Z2S TFT - gateway glue (setup / loop / Zigbee events / web uploads)
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY) && !defined(TFT_HOST_SIM)

#include <atomic>
#include <Arduino.h>

#include "tft_gateway.h"
#include "tft_driver.h"
#include "tft_images.h"
#include "tft_remote.h"
#include "tft_scenes.h"
#include "tft_scripts.h"
#include "tft_z2s_bridge.h"

// A layout uploaded by the web editor waits here (PSRAM) until loopTask
// stores it, so the LittleFS write never runs on the async_tcp task. The
// pointer changes hands, whoever takes it out frees it.
static std::atomic<TftConfigFile*> s_pending{nullptr};

// Commands per loop() pass: the queue holds 12, a burst of taps drains in a
// few passes without stalling SuplaDevice.iterate()
static constexpr uint8_t TFT_CMDS_PER_LOOP = 4;

void tftGatewaySetup(bool config_mode) {
  if (!tftConfigLoad()) {
    log_e("[TFT] not enough PSRAM - gateway runs without the display");
    return;
  }

  if (config_mode) tftBridgeSetConfigMode();
  else {
    tftImagesBegin();
    tftRemoteBegin();
    tftScriptsBegin();
    tftScenesBegin();
  }

  TftDisplaySettings d;
  tftConfigCopyDisplayOut(d);
  if (!tftDriverBegin(d.rotation, d.active_brightness,
                      (d.flags & TFT_DISP_FLAG_INVERT) != 0)) {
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
  tftBridgeConfigModeLoop();
  tftImagesLoop();
  tftRemoteLoop();
  tftScriptsLoop();
  tftScenesLoop();

  if (s_pending.load(std::memory_order_relaxed)) {
    TftConfigFile* cfg = s_pending.exchange(nullptr, std::memory_order_acquire);
    if (tftConfigCommit(*cfg)) {
      log_i("[TFT] new layout stored");
      tftRemoteLayoutChanged();
    } else {
      log_e("[TFT] storing the new layout failed");
    }
    tftConfigFree(cfg);
  }
}

void tftGatewayOnNetworkOpen(uint8_t permit_duration_s) {
  tftBridgeOnNetworkOpen(permit_duration_s);
  if (permit_duration_s) tftRequestWake();
}

bool tftGatewaySubmitConfig(const TftConfigFile& cfg) {
  TftConfigFile* fresh = tftConfigAlloc();
  if (!fresh) return false;
  memcpy(fresh, &cfg, sizeof(*fresh));
  if (!tftConfigSanitize(*fresh)) {
    tftConfigFree(fresh);
    return false;
  }
  // an older upload still waiting is replaced
  tftConfigFree(s_pending.exchange(fresh, std::memory_order_acq_rel));
  return true;
}

#endif  // USE_TFT_DISPLAY && !TFT_HOST_SIM
