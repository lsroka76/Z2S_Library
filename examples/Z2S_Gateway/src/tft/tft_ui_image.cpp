// ============================================================================
// Z2S TFT - draws an uploaded picture (tft_images.h). UI task only.
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

#include <new>
#include "tft_ui_internal.h"

namespace tftui {

namespace {

// Belongs to one lv_image, freed with it
struct Picture {
  TftImagePtr    img;                 // the original, or
  uint8_t*       scaled = nullptr;    // a smaller copy
  lv_image_dsc_t dsc    = {};
  ~Picture() { tftImageFree(scaled); }
};

void deletedCb(lv_event_t* e) { delete static_cast<Picture*>(lv_event_get_user_data(e)); }

// One axis of a smaller copy: source pixels first..last lie under target pixel
// i, and how much of each (0..FULL)
constexpr int32_t FULL = 64;
struct Span {
  int32_t from, to, first, last;                    // from, to in 1/FULL source pixels
  Span(int32_t i, int32_t src, int32_t dst)
      : from(i * src * FULL / dst), to(LV_MAX((i + 1) * src * FULL / dst, from + 1)),
        first(from / FULL), last((to - 1) / FULL) {}
  uint32_t weight(int32_t k) const {
    return static_cast<uint32_t>(LV_MIN(to, (k + 1) * FULL) - LV_MAX(from, k * FULL));
  }
};

// Averages the source pixels under each target pixel, weighted by area and
// opacity. Same layout as the original: colours, then (alpha) opacity.
void scaleDown(const TftImage& s, uint8_t* out, int32_t dw, int32_t dh) {
  const uint16_t* spx = reinterpret_cast<const uint16_t*>(s.px);
  const uint8_t*  sa  = s.alpha ? s.px + static_cast<size_t>(s.w) * s.h * 2 : nullptr;
  uint16_t* dpx = reinterpret_cast<uint16_t*>(out);
  uint8_t*  da  = out + static_cast<size_t>(dw) * dh * 2;
  for (int32_t y = 0; y < dh; ++y) {
    const Span sy(y, s.h, dh);
    for (int32_t x = 0; x < dw; ++x) {
      const Span sx(x, s.w, dw);
      uint64_t r = 0, g = 0, b = 0, a = 0;
      for (int32_t v = sy.first; v <= sy.last; ++v) {
        const uint32_t wy = sy.weight(v);
        for (int32_t u = sx.first; u <= sx.last; ++u) {
          const int32_t  i = v * s.w + u;
          const uint32_t c = spx[i], k = wy * sx.weight(u) * (sa ? sa[i] : 255U);
          r += (c >> 11) * k;
          g += ((c >> 5) & 0x3FU) * k;
          b += (c & 0x1FU) * k;
          a += k;
        }
      }
      uint32_t c = 0;
      if (a) {
        c = static_cast<uint32_t>((r + a / 2) / a) << 11 | static_cast<uint32_t>((g + a / 2) / a) << 5 |
            static_cast<uint32_t>((b + a / 2) / a);
      }
      *dpx++ = static_cast<uint16_t>(c);
      if (sa) *da++ = static_cast<uint8_t>(a / (static_cast<uint32_t>(sx.to - sx.from) * (sy.to - sy.from)));
    }
  }
}

}  // namespace

lv_obj_t* pictureCreate(lv_obj_t* parent, const TftImagePtr& img, int32_t max_w, int32_t max_h) {
  if (!img || max_w < 1 || max_h < 1) return nullptr;
  int32_t w = img->w, h = img->h;
  if (w > max_w) { h = LV_MAX(h * max_w / w, 1); w = max_w; }
  if (h > max_h) { w = LV_MAX(w * max_h / h, 1); h = max_h; }

  Picture* p = new (std::nothrow) Picture();
  if (!p) return nullptr;
  const uint32_t size = static_cast<uint32_t>(w) * h * (img->alpha ? 3U : 2U);
  if (w == img->w && h == img->h) {
    p->img = img;
  } else {
    p->scaled = tftImageAlloc(size);
    if (!p->scaled) { delete p; return nullptr; }
    scaleDown(*img, p->scaled, w, h);
  }
  p->dsc.header.magic  = LV_IMAGE_HEADER_MAGIC;
  p->dsc.header.cf     = img->alpha ? LV_COLOR_FORMAT_RGB565A8 : LV_COLOR_FORMAT_RGB565;
  p->dsc.header.w      = w;
  p->dsc.header.h      = h;
  p->dsc.header.stride = w * 2;
  p->dsc.data_size     = size;
  p->dsc.data          = p->scaled ? p->scaled : img->px;

  lv_obj_t* o = lv_image_create(parent);
  lv_image_set_src(o, &p->dsc);
  lv_obj_add_event_cb(o, deletedCb, LV_EVENT_DELETE, p);
  return o;
}

}  // namespace tftui

#endif  // USE_TFT_DISPLAY
