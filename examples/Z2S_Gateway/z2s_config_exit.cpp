#include "z2s_config_exit.h"

#include <Arduino.h>
#include <WebServer.h>
#include <supla/storage/config.h>
#include <supla/storage/storage.h>

#include <atomic>

namespace {

bool                  s_active = false;
std::atomic<bool>     s_used{false};
std::atomic<uint32_t> s_last_ms{0};

}  // namespace

void Z2S_configExitBegin(WebServer *server) {

  if (server)
    // after the request: a firmware upload can take minutes, and loop()
    // stands still until it ends
    server->addMiddleware([](WebServer &, Middleware::Callback next) {
      const bool handled = next();
      Z2S_configExitNoteUse();
      return handled;
    });
  s_last_ms = millis();
  s_active  = true;
}

void Z2S_configExitNoteUse() {
  s_last_ms = millis();
  s_used    = true;
}

bool Z2S_configExitDue() {

  if (!s_active) return false;
  const uint32_t limit =
    s_used ? Z2S_CONFIG_EXIT_IDLE_MS : Z2S_CONFIG_EXIT_UNUSED_MS;
  // last_ms first: a touch in between must not give a negative difference
  const uint32_t last_ms = s_last_ms;
  if (millis() - last_ms < limit) return false;

  auto *cfg = Supla::Storage::ConfigInstance();
  if (!cfg || !cfg->isMinimalConfigReady(false)) {
    s_last_ms = millis();  // not set up: look again later
    return false;
  }
  s_active = false;
  return true;
}
