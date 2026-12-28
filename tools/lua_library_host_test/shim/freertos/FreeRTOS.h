#pragma once
#include <cstdint>
typedef uint32_t TickType_t;
#define pdTRUE 1
#define pdMS_TO_TICKS(x) (x)
#define portMAX_DELAY 0xFFFFFFFFU
// what another task does while this one waits
inline void (*g_other_task)() = nullptr;
inline void vTaskDelay(TickType_t) { if (g_other_task) g_other_task(); }
