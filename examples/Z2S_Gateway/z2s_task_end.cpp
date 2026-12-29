#include "z2s_task_end.h"

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace {

// More than the gateway has tasks that can end
constexpr uint8_t MAX_ENDED = 8;

portMUX_TYPE     s_mux = portMUX_INITIALIZER_UNLOCKED;
TaskHandle_t     s_ended[MAX_ENDED] = {};
volatile uint8_t s_count = 0;

}  // namespace

void Z2S_endTask() {

  bool added = false;
  taskENTER_CRITICAL(&s_mux);
  if (s_count < MAX_ENDED) {
    s_ended[s_count] = xTaskGetCurrentTaskHandle();
    s_count = s_count + 1;
    added = true;
  }
  taskEXIT_CRITICAL(&s_mux);

  if (!added) vTaskDelete(nullptr);  // no place left: the idle task has to do it
  for (;;) vTaskSuspend(nullptr);
}

void Z2S_deleteEndedTasks() {

  while (s_count) {

    TaskHandle_t task = nullptr;
    taskENTER_CRITICAL(&s_mux);
    if (s_count) {
      s_count = s_count - 1;
      task = s_ended[s_count];
    }
    taskEXIT_CRITICAL(&s_mux);
    if (!task) return;

    // It may still be on its way from the list to vTaskSuspend(). Deleting a
    // running task would leave the work to the idle task again.
    while (eTaskGetState(task) != eSuspended) vTaskDelay(1);
    vTaskDelete(task);
  }
}
