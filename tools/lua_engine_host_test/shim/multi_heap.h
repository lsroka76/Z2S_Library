#pragma once
// A first-fit heap in the given memory: simple, but all blocks are inside the
// arena (the engine tells its own blocks by their address)
#include <cstddef>
#include <cstdint>
#include <cstring>
struct MhBlock { size_t size; size_t used; };                  // size with this header
struct MhHeap { uint8_t* end; size_t pad; };
typedef MhHeap* multi_heap_handle_t;
struct multi_heap_info_t { size_t largest_free_block; };
inline MhBlock* mhFirst(MhHeap* h) { return reinterpret_cast<MhBlock*>(h + 1); }
inline MhBlock* mhNext(MhBlock* b) { return reinterpret_cast<MhBlock*>(reinterpret_cast<uint8_t*>(b) + b->size); }
inline multi_heap_handle_t multi_heap_register(void* p, size_t n) {
  MhHeap* h = static_cast<MhHeap*>(p);
  n &= ~size_t{15};
  h->end = static_cast<uint8_t*>(p) + n;
  *mhFirst(h) = {n - sizeof(MhHeap), 0};
  return h;
}
inline void mhJoin(MhHeap* h, MhBlock* b) {
  for (MhBlock* n = mhNext(b); reinterpret_cast<uint8_t*>(n) < h->end && !n->used; n = mhNext(b)) b->size += n->size;
}
inline void* multi_heap_malloc(multi_heap_handle_t h, size_t n) {
  constexpr size_t A = 2 * sizeof(void*) - 1;
  n = (n + sizeof(MhBlock) + A) & ~A;
  for (MhBlock* b = mhFirst(h); reinterpret_cast<uint8_t*>(b) < h->end; b = mhNext(b)) {
    if (b->used) continue;
    mhJoin(h, b);
    if (b->size < n) continue;
    if (b->size - n >= 32) {
      MhBlock* r = reinterpret_cast<MhBlock*>(reinterpret_cast<uint8_t*>(b) + n);
      *r = {b->size - n, 0};
      b->size = n;
    }
    b->used = 1;
    return b + 1;
  }
  return nullptr;
}
inline void multi_heap_free(multi_heap_handle_t, void* p) { if (p) static_cast<MhBlock*>(p)[-1].used = 0; }
inline void* multi_heap_realloc(multi_heap_handle_t h, void* p, size_t n) {
  const size_t old = static_cast<MhBlock*>(p)[-1].size - sizeof(MhBlock);
  if (n <= old) return p;
  void* q = multi_heap_malloc(h, n);
  if (q) { memcpy(q, p, old); multi_heap_free(h, p); }
  return q;
}
inline void multi_heap_get_info(multi_heap_handle_t h, multi_heap_info_t* i) {
  i->largest_free_block = 0;
  for (MhBlock* b = mhFirst(h); reinterpret_cast<uint8_t*>(b) < h->end; b = mhNext(b))
    if (!b->used && b->size > i->largest_free_block) i->largest_free_block = b->size;
}
