#pragma once
#include <cstring>
#include <deque>
#include <string>
#include "FreeRTOS.h"
struct StaticQueue_t {};
struct Queue { size_t item, depth; std::deque<std::string> q; };
typedef Queue* QueueHandle_t;
struct QueueEmpty {};                       // ends the worker loop: nothing left to do
inline QueueHandle_t xQueueCreateStatic(size_t depth, size_t item, uint8_t*, StaticQueue_t*) { return new Queue{item, depth, {}}; }
inline QueueHandle_t xQueueCreate(size_t depth, size_t item) { return new Queue{item, depth, {}}; }
inline int xQueueSend(QueueHandle_t h, const void* p, TickType_t) {
  if (h->q.size() >= h->depth) return 0;
  h->q.emplace_back(static_cast<const char*>(p), h->item);
  return pdTRUE;
}
inline int xQueueSendToBack(QueueHandle_t h, const void* p, TickType_t t) { return xQueueSend(h, p, t); }
inline int xQueueSendToFront(QueueHandle_t h, const void* p, TickType_t) {
  h->q.emplace_front(static_cast<const char*>(p), h->item);
  return pdTRUE;
}
inline int xQueueReceive(QueueHandle_t h, void* p, TickType_t wait) {
  if (h->q.empty()) { if (wait) throw QueueEmpty(); return 0; }
  memcpy(p, h->q.front().data(), h->item);
  h->q.pop_front();
  return pdTRUE;
}
inline unsigned uxQueueMessagesWaiting(QueueHandle_t h) { return h->q.size(); }
