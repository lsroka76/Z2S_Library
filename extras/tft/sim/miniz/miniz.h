#pragma once
// Host simulator: the part of miniz that tft_images.cpp uses from the ROM of the
// ESP32-S3, done by zlib. To test with the real code instead:
//   git clone https://github.com/richgel999/miniz, add miniz_tinfl.c to the build
//   and MINIZ_INC=-I<its folder>
#include <string.h>
#include <zlib.h>

enum {
  TINFL_FLAG_PARSE_ZLIB_HEADER = 1,
  TINFL_FLAG_HAS_MORE_INPUT = 2,
  TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF = 4
};
typedef enum {
  TINFL_STATUS_FAILED = -1,
  TINFL_STATUS_DONE = 0,
  TINFL_STATUS_NEEDS_MORE_INPUT = 1,
  TINFL_STATUS_HAS_MORE_OUTPUT = 2
} tinfl_status;
struct tinfl_decompressor { int state; z_stream s; };
#define tinfl_init(r) do { (r)->state = 0; } while (0)

// zlib's memory is given back at the end or at an error; an abandoned job leaks it
static inline tinfl_status tinfl_decompress(tinfl_decompressor* r, const unsigned char* in, size_t* in_n,
                                            unsigned char*, unsigned char* out, size_t* out_n, unsigned) {
  if (!r->state) {
    memset(&r->s, 0, sizeof(r->s));
    inflateInit(&r->s);
    r->state = 1;
  }
  unsigned char none;
  const size_t want = *out_n;
  r->s.next_in = const_cast<unsigned char*>(in);
  r->s.avail_in = static_cast<uInt>(*in_n);
  r->s.next_out = want ? out : &none;
  r->s.avail_out = static_cast<uInt>(want);
  const int e = inflate(&r->s, Z_NO_FLUSH);
  *in_n -= r->s.avail_in;
  *out_n = want - r->s.avail_out;
  if (e == Z_OK || e == Z_BUF_ERROR)
    return r->s.avail_in || !r->s.avail_out ? (want && !r->s.avail_out ? TINFL_STATUS_HAS_MORE_OUTPUT
                                                                     : TINFL_STATUS_NEEDS_MORE_INPUT)
                                            : TINFL_STATUS_NEEDS_MORE_INPUT;
  inflateEnd(&r->s);
  return e == Z_STREAM_END ? TINFL_STATUS_DONE : TINFL_STATUS_FAILED;
}
