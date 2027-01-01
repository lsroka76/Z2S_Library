#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#define log_e(...) ((void)0)
#define log_w(...) ((void)0)
#define log_i(...) ((void)0)
#define log_d(...) ((void)0)
extern uint32_t g_now;                      // the test's clock
inline uint32_t millis() { return g_now; }
#define RTC_NOINIT_ATTR
