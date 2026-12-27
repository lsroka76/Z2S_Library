#pragma once

// Smaller gateway builds with logs, to save flash. The workflow (unified.yml)
// gives this file to the compiler with -include in the gateway builds with
// logs, except the TFT ones, so it comes first in every C and C++ file: the
// core, the libraries and the sketch. No source file includes it. A build
// without the -include works too, it is only bigger.
//
// 1. Z2S_log.h: the core and the libraries get the short log format too.
//    Their lines lose the function name, warnings and infos also the line
//    number. While diagnostic mode records, their lines are saved too.
//
// 2. SuplaDevice checks its log level at run time, so its debug and verbose
//    texts are in the firmware even when they are never printed. Leave them
//    out, unless DebugLevel is debug or verbose (setLogLevel() in
//    Z2S_Gateway.ino follows it). Both macros have an #ifndef in
//    supla/log_wrapper.h.

#include "Z2S_log.h"

#if (ARDUHAL_LOG_LEVEL < ARDUHAL_LOG_LEVEL_DEBUG) && !defined(SUPLA_DISABLE_LOGS)
#define SUPLA_LOG_DEBUG(...)   do {} while (0)
#define SUPLA_LOG_VERBOSE(...) do {} while (0)
#endif
