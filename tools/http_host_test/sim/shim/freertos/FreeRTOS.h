#pragma once
#include <condition_variable>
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
inline BaseType_t xTaskCreate(void (*fn)(void *), const char *, uint32_t, void *arg, unsigned, TaskHandle_t *h) {
  if (g_fail_task_create) return 0;
  if (h) *h = h;
  std::thread(fn, arg).detach();
  return pdPASS;
}
// notifications for the one task that uses them
#define portMAX_DELAY 0xFFFFFFFFu
inline std::mutex g_note_mutex;
inline std::condition_variable g_note_cv;
inline unsigned g_notes = 0;
inline void xTaskNotifyGive(TaskHandle_t) {
  { std::lock_guard<std::mutex> l(g_note_mutex); g_notes++; }
  g_note_cv.notify_one();
}
inline unsigned ulTaskNotifyTake(BaseType_t, TickType_t) {
  std::unique_lock<std::mutex> l(g_note_mutex);
  g_note_cv.wait(l, [] { return g_notes > 0; });
  const unsigned n = g_notes;
  g_notes = 0;
  return n;
}
inline void vTaskDelete(void *) { pthread_exit(nullptr); }
inline void vTaskDelay(TickType_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
inline UBaseType_t uxTaskGetStackHighWaterMark(void *) { return 0; }
