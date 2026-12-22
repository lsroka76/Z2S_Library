#pragma once

// Diagnostic mode: records the log to flash, so that a problem can be
// reported without a serial cable. See docs/user-guide/troubleshooting.md.
//
// Only in builds with DebugLevel info or higher ("logs" files). no_logs
// builds have no log lines to record, so nothing here is compiled in.
//
//   log line -> hide private data -> 4 KB ring in RTC memory (survives a
//   crash) -> writer task -> 2 rotating files in /z2s_gateway
//
// Start / stop / delete / loop: Arduino loopTask only (GUI callbacks and
// telnet commands run there). Status, reader: any task.

#include "esp32-hal-log.h"

#define Z2S_DIAG_ENABLED (ARDUHAL_LOG_LEVEL >= ARDUHAL_LOG_LEVEL_INFO)

#if Z2S_DIAG_ENABLED

#include <stddef.h>
#include <stdint.h>

class AsyncWebServer;

constexpr uint32_t Z2S_DIAG_HOURS_DEFAULT = 2;
constexpr uint32_t Z2S_DIAG_HOURS_MAX     = 24;

// First thing in setup(): goes on with a recording that was running before
// the restart. Lines stay in RTC memory until Z2S_diagStartWriter().
void Z2S_diagEarlyBegin();

// setup(), once LittleFS and the Supla config are available
void Z2S_diagStartWriter();

// true = the state has changed (refresh the GUI)
bool Z2S_diagLoop();

// Planned restart, before file I/O is blocked
void Z2S_diagFlushForRestart();

// Deletes the previous report. nullptr = started, otherwise why not.
const char *Z2S_diagStart(uint32_t hours);
void Z2S_diagStop();
const char *Z2S_diagDelete();

bool Z2S_diagIsRecording();
bool Z2S_diagHasReport();  // finished and ready to download

// One or two lines, "<br>" between them when html is set
size_t Z2S_diagStatus(char *buf, size_t size, bool html);

/*****************************************************************************/
// The report: header, older file, newer file

struct Z2S_DiagReader {
  uint8_t  part  = 0;
  uint32_t pos   = 0;
  uint32_t epoch = 0;  // 0 = not opened

  bool open();
  // bytes read, 0 = end, -1 = file system busy, try again
  int read(uint8_t *buf, size_t size);
};

// GET /diag/report
void Z2S_registerDiagRoute(AsyncWebServer *server);

// telnet REPORT: sent in pieces from Z2S_diagLoop()
bool Z2S_diagTelnetReport();
void Z2S_diagTelnetCancel();

#endif  // Z2S_DIAG_ENABLED
