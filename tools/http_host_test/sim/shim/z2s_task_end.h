#pragma once
// Host simulation: a finished thread needs no cleanup by loop()
#include "freertos/FreeRTOS.h"
[[noreturn]] inline void Z2S_endTask() { pthread_exit(nullptr); }
inline void Z2S_deleteEndedTasks() {}
