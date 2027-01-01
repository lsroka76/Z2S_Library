#pragma once
#include "FreeRTOS.h"
struct StaticTask_t {};
typedef void* TaskHandle_t;
inline TaskHandle_t xTaskGetCurrentTaskHandle() { return nullptr; }
inline unsigned uxTaskGetStackHighWaterMark(void*) { return 1000; }
// the test calls the worker loop itself
template <class... A> TaskHandle_t xTaskCreateStaticPinnedToCore(A...) { static int t; return &t; }
template <class... A> BaseType_t xTaskCreatePinnedToCore(A...) { return pdPASS; }
