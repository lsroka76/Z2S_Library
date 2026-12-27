#include "z2s_suplan.h"

#include <Arduino.h>
#include <SuplaDevice.h>

// Without SupLAN, as before 1.9.69
static constexpr uint8_t PROTO_VERSION = 28;

#if Z2S_ENABLE_SUPLAN

#include <atomic>
#include <esp_system.h>

#include <Z2S_log.h>
#include <supla/protocol/protocol_layer.h>
#include <supla/protocol/suplan_protocol.h>
#include <supla/storage/config.h>
#include <supla/storage/storage.h>
#include <supla/suplan/suplan_server_identity.h>
#include <suplan/suplan_config.h>

// The SDK's default on the ESP32: 32 devices, 64 access entries. Memory use
// was estimated for this one.
static_assert(SUPLAN_PROFILE == SUPLAN_PROFILE_STANDARD, "SupLAN profile");

namespace {

// uint8, missing = off
constexpr const char KEY[] = "Z2S_suplan";
enum Setting : uint8_t { OFF = 0, ON = 1, OFF_AFTER_FAILURE = 2 };

// A gateway that keeps crashing with SupLAN on (memory) must stay reachable
constexpr uint32_t CRASH_MAGIC   = 0x534C4331;
constexpr uint32_t CRASH_MAX     = 3;
constexpr uint32_t CRASH_LOOP_MS = 10 * 60 * 1000;

RTC_NOINIT_ATTR uint32_t s_crash_magic;
RTC_NOINIT_ATTR uint32_t s_crashes;

bool s_running = false;

// Written by the loop task, read by the GUI and telnet
std::atomic<bool>     s_accepted{false};
std::atomic<bool>     s_socket_open{false};
std::atomic<uint16_t> s_remote{0};
std::atomic<uint16_t> s_available{0};

uint8_t readSetting() {
  uint8_t value = OFF;
  auto *cfg = Supla::Storage::ConfigInstance();
  if (cfg) cfg->getUInt8(KEY, &value);
  return value;
}

bool writeSetting(uint8_t value) {
  auto *cfg = Supla::Storage::ConfigInstance();
  if (!cfg) return false;
  // off is the default: no key, the settings are as they were before
  if (value == OFF)
    cfg->eraseKey(KEY);
  else if (!cfg->setUInt8(KEY, value))
    return false;
  return cfg->commit();
}

bool crashLoop() {
  if (s_crash_magic != CRASH_MAGIC) {
    s_crash_magic = CRASH_MAGIC;
    s_crashes     = 0;
  }
  switch (esp_reset_reason()) {
    case ESP_RST_PANIC:
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
      s_crashes++;
      break;
    default:
      s_crashes = 0;
  }
  return s_crashes >= CRASH_MAX;
}

Supla::Protocol::SupLan *findLayer() {
  for (auto *layer = Supla::Protocol::ProtocolLayer::first(); layer;
       layer = layer->next())
    if (layer->isSupLan())
      return static_cast<Supla::Protocol::SupLan *>(layer);
  return nullptr;
}

}  // namespace

/*****************************************************************************/

bool Z2S_suplanEnabled(bool *failed) {
  const uint8_t value = readSetting();
  if (failed) *failed = (value == OFF_AFTER_FAILURE);
  return value == ON;
}

bool Z2S_suplanSetEnabled(bool enabled) {
  const bool saved = writeSetting(enabled ? ON : OFF);
  if (saved)
    log_i("SupLAN %s (after restart)", enabled ? "enabled" : "disabled");
  else
    log_e("SupLAN: saving the switch failed");
  return saved;
}

bool Z2S_suplanRunning() {
  return s_running;
}

void Z2S_suplanStatusText(char *buf, size_t size) {

  bool failed = false;
  const bool enabled = Z2S_suplanEnabled(&failed);

  if (!s_running) {
    snprintf(buf, size, "%s",
             enabled ? "on after a restart" :
             failed  ? "switched off by the gateway: it could not start or "
                       "kept restarting" : "off");
    return;
  }
  snprintf(buf, size, "%s, %s, remote channels: %u, with a value: %u%s",
           s_accepted ? "accepted by the server" : "waiting for the server",
           s_socket_open ? "network port open" : "network port closed",
           (unsigned)s_remote, (unsigned)s_available,
           enabled ? "" : " (off after a restart)");
}

/*****************************************************************************/

void Z2S_suplaBegin() {

  if (!Z2S_suplanEnabled()) {
    SuplaDevice.begin(PROTO_VERSION);
    return;
  }

  if (crashLoop()) {
    log_e("SupLAN: switched off after %lu crashes in a row",
          (unsigned long)s_crashes);
    s_crashes = 0;
    writeSetting(OFF_AFTER_FAILURE);
    SuplaDevice.begin(PROTO_VERSION);
    return;
  }

  const uint32_t heap_before = ESP.getFreeHeap();
  const bool requested = SuplaDevice.enableSupLan();
  SuplaDevice.begin(requested ? SUPLA_SUPLAN_MIN_PROTO_VERSION : PROTO_VERSION);

  // begin() also returns false for reasons of its own (no Wi-Fi settings yet)
  auto *layer = findLayer();
  s_running = layer && layer->isSupLanServerCapable();
  if (s_running) {
    log_i("SupLAN on, Supla start used %ld B of heap",
          (long)heap_before - (long)ESP.getFreeHeap());
    return;
  }

  log_e("SupLAN could not start (free heap %u B, largest block %u B)",
        (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
  const bool saved = writeSetting(OFF_AFTER_FAILURE);
  // enableSupLan() refused: begin() ran as without SupLAN, nothing to repair
  if (!requested) return;
  if (!saved) {
    // a restart would end up here again
    log_e("SupLAN: saving the switch failed, Supla is not running");
    return;
  }
  log_e("SupLAN switched off, restarting");
  delay(100);
  ESP.restart();
}

void Z2S_suplanLoop() {

  if (!s_running) return;

  static uint32_t last_ms = 0;
  if (millis() - last_ms < 5000) return;
  last_ms = millis();

  if (s_crashes && (millis() > CRASH_LOOP_MS)) s_crashes = 0;

  const auto *identity = Supla::Device::ServerIdentity::current();
  s_accepted = identity && identity->acceptedForRegistration();

  auto *layer = findLayer();
  s_socket_open = layer && layer->isTransportOpen();
  auto *resources = layer ? layer->remoteResources() : nullptr;
  if (resources) {
    const auto summary = resources->snapshotSummary(millis());
    s_remote    = summary.resources;
    s_available = summary.available;
  }
}

#else  // !Z2S_ENABLE_SUPLAN

void Z2S_suplaBegin() {
  SuplaDevice.begin(PROTO_VERSION);
}

void Z2S_suplanLoop() {}

#endif
