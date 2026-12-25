#pragma once
#include <cstdlib>
struct StaticSemaphore_t { bool taken = false; };
typedef StaticSemaphore_t* SemaphoreHandle_t;
inline SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t* b) { return b; }
inline int xSemaphoreTake(SemaphoreHandle_t m, uint32_t) {
  if (m->taken) abort();          // one task here: a second take is a deadlock
  m->taken = true;
  return pdTRUE;
}
inline void xSemaphoreGive(SemaphoreHandle_t m) { m->taken = false; }
