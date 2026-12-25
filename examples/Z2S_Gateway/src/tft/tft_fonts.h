#pragma once

// ============================================================================
// Z2S TFT fonts: Montserrat Medium 4 bpp with ASCII, Latin-1 and Latin
// Extended-A (Polish ąćęłńóśźż and the rest of Central Europe), the LVGL
// LV_SYMBOL_* glyphs and the extra icons below. 48 / 72 px hold digits only
// (clocks). Generated with lv_font_conv 1.5.3 - see extras/tft/README.md.
// The sym fonts hold arrows, stars, maths and more icons; LVGL looks there for
// what the other fonts of the size don't have (their .fallback).
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

#include <lvgl.h>

extern const lv_font_t z2s_font_12;
extern const lv_font_t z2s_font_14;
extern const lv_font_t z2s_font_16;
extern const lv_font_t z2s_font_22;
extern const lv_font_t z2s_font_28;
extern const lv_font_t z2s_font_48;  // "0123456789:.-+%° CF,"
extern const lv_font_t z2s_font_72;  // "0123456789:"

extern const lv_font_t z2s_font_sym_12, z2s_font_sym_14, z2s_font_sym_16, z2s_font_sym_22,
                       z2s_font_sym_28;
// every character equally wide (DejaVu Sans Mono), lines as high as above; the
// icons come from the fonts above
extern const lv_font_t z2s_font_mono_12, z2s_font_mono_14, z2s_font_mono_16, z2s_font_mono_22,
                       z2s_font_mono_28;

// Extra FontAwesome 5 glyphs (UTF-8) present in z2s_font_14..28
#define TFT_SYMBOL_THERMO       "\xEF\x8B\x89"  // U+F2C9 thermometer-half
#define TFT_SYMBOL_BULB         "\xEF\x83\xAB"  // U+F0EB lightbulb
#define TFT_SYMBOL_FIRE         "\xEF\x81\xAD"  // U+F06D fire
#define TFT_SYMBOL_DOOR_OPEN    "\xEF\x94\xAB"  // U+F52B door-open
#define TFT_SYMBOL_DOOR_CLOSED  "\xEF\x94\xAA"  // U+F52A door-closed
#define TFT_SYMBOL_WALK         "\xEF\x95\x94"  // U+F554 walking (motion)
#define TFT_SYMBOL_WATER        "\xEF\x9D\xB3"  // U+F773 water
#define TFT_SYMBOL_CLOCK        "\xEF\x80\x97"  // U+F017 clock
#define TFT_SYMBOL_GRID         "\xEF\x80\x89"  // U+F009 th-large
#define TFT_SYMBOL_CHIP         "\xEF\x8B\x9B"  // U+F2DB microchip
#define TFT_SYMBOL_PLUG         "\xEF\x87\xA6"  // U+F1E6 plug
#define TFT_SYMBOL_SNOW         "\xEF\x8B\x9C"  // U+F2DC snowflake
#define TFT_SYMBOL_BOLT         "\xEF\x83\xA7"  // U+F0E7 bolt

#endif  // USE_TFT_DISPLAY
