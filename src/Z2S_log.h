#pragma once

// Shorter log lines for Z2S code, to save flash.
//
// The Arduino core's log_x() macros put this at every call site:
//   "[%6u][I][%s:%u] %s(): " + format, with calls to esp_timer_get_time(),
//   a 64-bit division and pathToFileName(__FILE__), plus __LINE__ and
//   __FUNCTION__ arguments.
// Here every call site only passes the level, the file's base name (a
// compile-time literal), the line (errors only) and the format. The prefix
// is written by one shared function, z2s_log_write().
//
// Output:  [   1234][I][z2s_web_gui.cpp] message
//          [   1234][E][z2s_web_gui.cpp:812] message
//
// Applies to every file that includes this header (directly or through
// ZigbeeGateway.h, Z2S_common.h or Z2S_ESPUI.h). Other libraries and the
// core keep their own format, except in the gateway builds with logs made by
// the workflow (z2s_logs_build.h). The log level still comes from
// CORE_DEBUG_LEVEL (the DebugLevel board option): below a level the macros
// stay as the core defines them (empty).
// Define Z2S_LOG_CORE_FORMAT to get the core's format back.

#include <stdarg.h>
#include "esp32-hal-log.h"

#ifdef __cplusplus
extern "C" {
#endif
void z2s_log_write(char level, const char *file, unsigned line,
                   const char *format, ...)
    __attribute__((format(printf, 4, 5)));

#if ARDUHAL_LOG_LEVEL >= ARDUHAL_LOG_LEVEL_INFO
// Second receiver of every line (diagnostic mode, z2s_diag.cpp), called in
// the task that logs. It must not log itself. nullptr = none.
typedef void (*z2s_log_hook_t)(char level, const char *file, unsigned line,
                               const char *format, va_list arg);
extern volatile z2s_log_hook_t z2s_log_hook;
#endif
#ifdef __cplusplus
}
#endif

#if !defined(USE_ESP_IDF_LOG) && !defined(Z2S_LOG_CORE_FORMAT)

#ifdef __FILE_NAME__
#define Z2S_LOG_FILE __FILE_NAME__
#else
#define Z2S_LOG_FILE __FILE__
#endif

#if ARDUHAL_LOG_LEVEL >= ARDUHAL_LOG_LEVEL_VERBOSE
#undef log_v
#define log_v(format, ...) z2s_log_write('V', Z2S_LOG_FILE, 0, format, ##__VA_ARGS__)
#endif

#if ARDUHAL_LOG_LEVEL >= ARDUHAL_LOG_LEVEL_DEBUG
#undef log_d
#define log_d(format, ...) z2s_log_write('D', Z2S_LOG_FILE, 0, format, ##__VA_ARGS__)
#endif

#if ARDUHAL_LOG_LEVEL >= ARDUHAL_LOG_LEVEL_INFO
#undef log_i
#define log_i(format, ...) z2s_log_write('I', Z2S_LOG_FILE, 0, format, ##__VA_ARGS__)
#endif

#if ARDUHAL_LOG_LEVEL >= ARDUHAL_LOG_LEVEL_WARN
#undef log_w
#define log_w(format, ...) z2s_log_write('W', Z2S_LOG_FILE, 0, format, ##__VA_ARGS__)
#endif

#if ARDUHAL_LOG_LEVEL >= ARDUHAL_LOG_LEVEL_ERROR
#undef log_e
#define log_e(format, ...) z2s_log_write('E', Z2S_LOG_FILE, __LINE__, format, ##__VA_ARGS__)
#endif

#endif
