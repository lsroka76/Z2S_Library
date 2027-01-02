#pragma once

// ============================================================================
// Z2S TFT - pictures uploaded in the web editor (logo, screensaver, "image"
// blocks of Lua pages)
//
// Files: tft_img_1.z2s ... tft_img_16.z2s in LittleFS, a TftImageHeader and
// the pixels as LVGL draws them (the browser scales and converts):
//   RGB565   w * h * 2 B, little-endian
//   RGB565A8 the same, then w * h B of opacity
// or, since 1.9.99, these bytes as a zlib stream that the browser compressed.
// It is unpacked while it is loaded, so a picture takes w * h * 2 (3) B of
// PSRAM either way.
//
// loopTask does all the file work in small steps (tftImagesLoop). The web task
// hands over uploads, the UI task asks for a picture and gets it a moment
// later. A picture in use is a shared_ptr, so deleting or replacing it never
// pulls the pixels away from the display. No LVGL here.
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

#include <memory>

static constexpr size_t   TFT_IMG_NAME_LEN  = 16;            // incl. '\0'
static constexpr uint16_t TFT_IMG_MAX_W     = 480;
static constexpr uint16_t TFT_IMG_MAX_H     = 320;
// Files of all pictures; the larger one with the 3.9 MB file system of a board
// with 16 MB of flash (8 full-screen pictures that are not compressed)
static constexpr size_t   TFT_IMG_MAX_TOTAL       = 1024U * 1024U;
static constexpr size_t   TFT_IMG_MAX_TOTAL_LARGE = 2560U * 1024U;

struct TftImageInfo {
  char     name[TFT_IMG_NAME_LEN] = {};    // a-z 0-9 _ -
  uint16_t w = 0, h = 0;
  bool     alpha = false;
  uint32_t packed = 0;                     // bytes of the zlib stream, 0 = not compressed
  size_t   bytes() const { return static_cast<size_t>(w) * h * (alpha ? 3U : 2U); }
  size_t   stored() const { return packed ? packed : bytes(); }
};

struct TftImage {                          // pixels in PSRAM
  uint16_t w = 0, h = 0;
  bool     alpha = false;
  uint8_t* px = nullptr;
  TftImage() = default;
  ~TftImage();
  TftImage(const TftImage&) = delete;
  TftImage& operator=(const TftImage&) = delete;
};
using TftImagePtr = std::shared_ptr<const TftImage>;

enum TftImageState : uint8_t {
  TFT_IMG_MISSING = 0,
  TFT_IMG_LOADING,       // ask again
  TFT_IMG_READY,
  TFT_IMG_NO_MEMORY,     // both: tried again after a while
  TFT_IMG_DAMAGED
};

// PSRAM, nullptr when short
uint8_t* tftImageAlloc(size_t bytes);
void     tftImageFree(void* p);

// --- loopTask ---------------------------------------------------------------
void tftImagesBegin();                     // reads the headers
void tftImagesLoop();                      // one step of saving, deleting, loading

// --- any task ---------------------------------------------------------------
bool          tftImageInfo(uint8_t slot, TftImageInfo& out);    // slot 1..16
uint8_t       tftImageFind(const char* name);                   // 0 = none
TftImageState tftImageGet(uint8_t slot, TftImagePtr& out);
uint32_t      tftImageChangeCount();       // a picture was stored or deleted

// --- web task ---------------------------------------------------------------
struct TftImagesStatus {
  size_t      used = 0;                    // bytes of all pictures in flash
  size_t      max_total = TFT_IMG_MAX_TOTAL;   // and how many there may be
  size_t      ram_free = 0;                // largest one (pixels) that can be loaded now
  bool        busy = false;                // saving or deleting
  const char* error = "";                  // of the last change, "" = fine
};
void tftImagesStatus(TftImagesStatus& out);

// nullptr = fine, otherwise why this picture can't be stored
const char* tftImageCheck(const TftImageInfo& info);
// px: info.stored() bytes. Takes px (from tftImageAlloc) over when it returns nullptr. A picture of the
// same name is replaced and keeps its slot.
const char* tftImageSubmit(const TftImageInfo& info, uint8_t* px);
bool        tftImageDelete(uint8_t slot);
// The stored bytes (zlib stream or pixels), for the preview; returns the bytes read
size_t      tftImageReadStored(uint8_t slot, size_t offset, uint8_t* dst, size_t len);

#endif  // USE_TFT_DISPLAY
