#pragma once
#include <mutex>
#include <thread>
#include <chrono>
#include <pthread.h>
typedef unsigned UBaseType_t;
typedef int BaseType_t;
typedef uint8_t StackType_t;
typedef unsigned TickType_t;
typedef void *TaskHandle_t;
#define pdPASS 1
#define pdTRUE 1
#define pdMS_TO_TICKS(x) (x)
struct portMUX_TYPE { std::recursive_mutex m; };
#define portMUX_INITIALIZER_UNLOCKED {}
#define taskENTER_CRITICAL(mux) (mux)->m.lock()
#define taskEXIT_CRITICAL(mux) (mux)->m.unlock()
extern int g_fail_task_create;
inline BaseType_t xTaskCreate(void (*fn)(void *), const char *, uint32_t, void *arg, unsigned, TaskHandle_t *) {
  if (g_fail_task_create) return 0;
  std::thread(fn, arg).detach();
  return pdPASS;
}
inline void vTaskDelete(void *) { pthread_exit(nullptr); }
inline void vTaskDelay(TickType_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
inline UBaseType_t uxTaskGetStackHighWaterMark(void *) { return 0; }
