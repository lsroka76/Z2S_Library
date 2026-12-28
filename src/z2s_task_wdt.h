#ifndef Z2S_TASK_WDT_H_
#define Z2S_TASK_WDT_H_

#include <esp_task_wdt.h>

// For work that may take several seconds in whatever task calls it. The web
// server's task (async_tcp) is watched: 5 s without a reset restart the gateway.
// Does nothing in a task that is not watched.
inline void Z2S_feedTaskWatchdog() {
  if (esp_task_wdt_status(nullptr) == ESP_OK) {
    esp_task_wdt_reset();
  }
}

#endif // Z2S_TASK_WDT_H_
