#pragma once
#include <sys/random.h>
inline void esp_fill_random(void *b, size_t n) { (void)!getrandom(b, n, 0); }
