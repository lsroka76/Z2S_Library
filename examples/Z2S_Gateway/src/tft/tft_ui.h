#pragma once

// ============================================================================
// Z2S TFT - UI entry points, called by the driver on the UI task only
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

#include <lvgl.h>

void tftUiInit(lv_display_t* disp);       // build frame + default view
void tftUiReloadLayout();                 // web editor saved a new layout
void tftUiOnChannelDirty(uint8_t ch);     // explicit change notification
void tftUiTick50ms();                     // power, 250 ms poll, 1 s clocks
// From the read callback of the touch input; x, y: on the screen, while pressed.
// false = hide this touch from LVGL
bool tftUiFilterTouch(bool raw_pressed, int32_t x, int32_t y);
void tftUiWake();                         // pairing / alert wake-up

#endif  // USE_TFT_DISPLAY
