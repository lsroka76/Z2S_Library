#pragma once
#include <cstdlib>
#include <cstddef>
#define MALLOC_CAP_INTERNAL 1
#define MALLOC_CAP_8BIT 2
#define MALLOC_CAP_SPIRAM 4
extern size_t g_fake_free, g_fake_largest;
inline size_t g_fake_psram = 5 << 20;
inline size_t heap_caps_get_free_size(unsigned c) { return c & MALLOC_CAP_SPIRAM ? g_fake_psram : g_fake_free; }
inline size_t heap_caps_get_largest_free_block(unsigned c) { return c & MALLOC_CAP_SPIRAM ? g_fake_psram : g_fake_largest; }
inline void *heap_caps_malloc(size_t n, unsigned) { return malloc(n); }
inline void *heap_caps_realloc(void *p, size_t n, unsigned) { return realloc(p, n); }
