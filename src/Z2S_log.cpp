#include "Z2S_log.h"

#include <stdarg.h>
#include "esp_timer.h"

// In esp32-hal-uart.c, not declared in esp32-hal-log.h.
extern "C" int log_printfv(const char *format, va_list arg);

#if ARDUHAL_LOG_LEVEL >= ARDUHAL_LOG_LEVEL_INFO
volatile z2s_log_hook_t z2s_log_hook = nullptr;
#endif

// Prefix, message and line end are three writes (no line buffer, so no
// extra stack in the calling task). Lines from different tasks could already
// interleave with the core's log_printf(), which takes no lock either.
extern "C" void z2s_log_write(char level, const char *file, unsigned line,
                              const char *format, ...) {
  unsigned long ms = (unsigned long)(esp_timer_get_time() / 1000ULL);
  if (line) {
    log_printf("[%6lu][%c][%s:%u] ", ms, level, file, line);
  } else {
    log_printf("[%6lu][%c][%s] ", ms, level, file);
  }
  va_list arg;
  va_start(arg, format);
  log_printfv(format, arg);
  va_end(arg);
  log_printf("\r\n");

#if ARDUHAL_LOG_LEVEL >= ARDUHAL_LOG_LEVEL_INFO
  z2s_log_hook_t hook = z2s_log_hook;
  if (hook) {
    va_start(arg, format);
    hook(level, file, line, format, arg);
    va_end(arg);
  }
#endif
}
