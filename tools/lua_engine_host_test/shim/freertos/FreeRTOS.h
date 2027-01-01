#pragma once
#include "portmacro.h"
#include <cstdint>
typedef uint32_t TickType_t;
typedef int BaseType_t;
typedef uint8_t StackType_t;
#define pdTRUE 1
#define pdPASS 1
#define pdMS_TO_TICKS(x) (x)
#define portMAX_DELAY 0xFFFFFFFFU
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define taskENTER_CRITICAL(m) ((void)(m))
#define taskEXIT_CRITICAL(m) ((void)(m))
inline void vTaskDelay(TickType_t) {}
