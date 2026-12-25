#pragma once
#include <cstdlib>
#define MALLOC_CAP_INTERNAL 1
#define MALLOC_CAP_8BIT 2
#define MALLOC_CAP_SPIRAM 4
inline void* heap_caps_malloc(size_t n, int) { return malloc(n); }
inline void* heap_caps_calloc(size_t c, size_t n, int) { return calloc(c, n); }
inline void heap_caps_free(void* p) { free(p); }
