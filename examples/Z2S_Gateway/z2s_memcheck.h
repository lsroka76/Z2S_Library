#pragma once

// Search for the "esp_timer" crash: the SDK timer meets a damaged Supla
// element (ESP32-S3, "logs" builds). It finds the damage, it doesn't repair it.
//
//   every 1 ms, timer task, 3 min after the start: are all elements intact?
//     If not: saves the evidence on its stack and stops the gateway, so that
//     the core dump holds it. The next report prints it.
//   every 5 s, loop task: are the marks around all heap blocks intact?
//     If not: a log line with the block. The gateway goes on.

#include "z2s_diag.h"

#if Z2S_DIAG_ENABLED && defined(CONFIG_IDF_TARGET_ESP32S3)
  #define Z2S_MEMCHECK_ENABLED 1
#else
  #define Z2S_MEMCHECK_ENABLED 0
#endif

#if Z2S_MEMCHECK_ENABLED

#include <stddef.h>

// setup(), before the first Supla element
void Z2S_memcheckBegin();

// Arduino loop task
void Z2S_memcheckLoop();

// Report header: state of the checks and the element list
size_t Z2S_memcheckReportSize();
size_t Z2S_memcheckReport(char *buf, size_t size);

// Evidence in the core dump in flash, 0 = none
size_t Z2S_memcheckCrashText(char *buf, size_t size);

#endif  // Z2S_MEMCHECK_ENABLED
