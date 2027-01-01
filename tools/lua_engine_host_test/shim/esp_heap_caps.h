#pragma once
#include <cstdlib>
#define MALLOC_CAP_INTERNAL 1
#define MALLOC_CAP_8BIT 2
#define MALLOC_CAP_SPIRAM 4
inline void* heap_caps_malloc(size_t n, int) { return malloc(n); }
inline void* heap_caps_calloc(size_t c, size_t n, int) { return calloc(c, n); }
inline void* heap_caps_realloc(void* p, size_t n, int) { return realloc(p, n); }
inline void* heap_caps_aligned_alloc(size_t a, size_t n, int) { return aligned_alloc(a < 16 ? 16 : a, (n + 15) & ~size_t{15}); }
inline void heap_caps_free(void* p) { free(p); }
inline size_t heap_caps_get_free_size(int) { return 150 * 1024; }
inline size_t heap_caps_get_largest_free_block(int) { return 100 * 1024; }
inline size_t heap_caps_get_total_size(int c) { return c & MALLOC_CAP_SPIRAM ? 8u << 20 : 300 * 1024; }
