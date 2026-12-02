#pragma once

#include <Arduino.h>

// Pushover notifications.
//
// Message text (from the Pushover tab or z2s.notify) is:
//   <message>[&key=value...]
// where key is one of the Pushover API fields listed in z2s_pushover.cpp
// (title, sound, priority, ...). A '&' that is not followed by a known
// "key=" stays part of the message.
//
// Templates are filled in when the message is queued:
//   {12}            value of channel 12
//   {12.humi}       named field (same names as z2s.get in Lua)
//   {12.voltage.2}  field of phase 2 (electricity meters)
//   {12|1}          1 decimal place (0..3), also {12.humi|0}
//   {time} {date}   local time HH:MM, date YYYY-MM-DD
// Anything else in braces is copied unchanged.

#define Z2S_PUSHOVER_MIN_INTERVAL_MS  10000UL  // same message index
#define Z2S_PUSHOVER_QUEUE_SIZE       8

// Safe from any task: queues message <message_index> from the Pushover tab.
void Z2S_pushoverRequest(uint16_t message_index);

// Safe from any task (Lua): queues free text, optionally with title and
// priority (-2..2, outside that range = not sent). Returns false when the
// queue is full or Pushover tokens are not set.
bool Z2S_pushoverNotify(const char *text, const char *title = nullptr,
                        int priority = 0x7F);

// Main loop only (GatewayEvents::iterateAlways): fills templates, applies
// the rate limit and starts the sender task.
void Z2S_pushoverLoop();

// Pure helpers, exposed for tests.
size_t Z2S_pushoverRenderTemplate(const char *in, char *out, size_t out_size);
