#pragma once
#include <cstdlib>
#include "FreeRTOS.h"
struct StaticSemaphore_t { bool taken = false; };
typedef StaticSemaphore_t* SemaphoreHandle_t;
inline SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t* b) { return b; }
inline SemaphoreHandle_t xSemaphoreCreateBinaryStatic(StaticSemaphore_t* b) { b->taken = true; return b; }
inline SemaphoreHandle_t xSemaphoreCreateMutex() { return new StaticSemaphore_t; }
inline SemaphoreHandle_t xSemaphoreCreateBinary() { return new StaticSemaphore_t{true}; }
inline int xSemaphoreTake(SemaphoreHandle_t m, uint32_t wait) {
  if (m->taken) { if (wait) abort(); return 0; }   // one task here: a deadlock
  m->taken = true;
  return pdTRUE;
}
inline int xSemaphoreGive(SemaphoreHandle_t m) { m->taken = false; return pdTRUE; }
