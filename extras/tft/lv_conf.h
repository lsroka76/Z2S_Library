/**
 * lv_conf.h for the Z2S TFT build (LVGL 9.3.x, ESP32-S3 + PSRAM)
 *
 * Arduino looks for it next to the lvgl library folder:
 *   <Arduino user dir>/libraries/lv_conf.h
 * The CI copies it there (unified.yml, "Install TFT Libraries").
 */

#if 1

#ifndef LV_CONF_H
#define LV_CONF_H

/* Color format: 16-bit, rendered straight into RGB565_SWAPPED for zero-copy ST7796 SPI DMA */
#define LV_COLOR_DEPTH                      16
#define LV_DRAW_SW_SUPPORT_RGB565_SWAPPED   1

/* Isolated fixed 256 KB TLSF pool in PSRAM (zero internal SRAM fragmentation) */
#define LV_USE_STDLIB_MALLOC                LV_STDLIB_BUILTIN
#define LV_USE_STDLIB_STRING                LV_STDLIB_BUILTIN
#define LV_USE_STDLIB_SPRINTF               LV_STDLIB_BUILTIN
#define LV_MEM_SIZE                         (256U * 1024U)
#define LV_MEM_ADR                          0
#define LV_MEM_POOL_INCLUDE                 "esp_heap_caps.h"
#define LV_MEM_POOL_ALLOC(size)             heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#define LV_MEM_POOL_EXPAND_SIZE             0

/* Single-task ownership: every lv_* call runs on the tft_ui task (core 1) */
#define LV_USE_OS                           LV_OS_NONE
#define LV_DEF_REFR_PERIOD                  20

/* Software renderer only */
#define LV_USE_DRAW_SW                      1
#define LV_DRAW_SW_DRAW_UNIT_CNT            1

/* The UI uses its own fonts (z2s_font_14..72, Polish letters included).
 * Montserrat 14 stays as the theme default for anything not styled. */
#define LV_FONT_MONTSERRAT_14               1
#define LV_FONT_DEFAULT                     &lv_font_montserrat_14

/* Dark default theme (scrollbars, focus outlines) */
#define LV_USE_THEME_DEFAULT                1
#define LV_THEME_DEFAULT_DARK               1

/* Trim unused demos / logging / monitors */
#define LV_USE_LOG                          0
#define LV_USE_SYSMON                       0
#define LV_USE_PERF_MONITOR                 0
#define LV_USE_MEM_MONITOR                  0
#define LV_USE_DEMO_WIDGETS                 0
#define LV_USE_DEMO_BENCHMARK               0
#define LV_USE_DEMO_STRESS                  0
#define LV_USE_DEMO_MUSIC                   0

/* Widgets the UI does not use */
#define LV_USE_CALENDAR                     0
#define LV_USE_CHART                        0
#define LV_USE_TABLE                        0
#define LV_USE_TABVIEW                      0
#define LV_USE_TILEVIEW                     0
#define LV_USE_MENU                         0
#define LV_USE_SPINBOX                      0
#define LV_USE_ROLLER                       0
#define LV_USE_DROPDOWN                     0
#define LV_USE_LIST                         0
#define LV_USE_MSGBOX                       0
#define LV_USE_WIN                          0
#define LV_USE_SPAN                         0
#define LV_USE_IMAGEBUTTON                  0
#define LV_USE_ANIMIMG                      0
#define LV_USE_LED                          0
#define LV_USE_LINE                         0
#define LV_USE_SCALE                        0
#define LV_USE_CHECKBOX                     0
#define LV_USE_SWITCH                       0

/* QR codes of the config mode screen (a canvas inside) */
#define LV_USE_CANVAS                       1
#define LV_USE_QRCODE                       1

/* On-screen keyboard of the config mode screen */
#define LV_USE_BUTTONMATRIX                 1
#define LV_USE_TEXTAREA                     1
#define LV_USE_KEYBOARD                     1

#endif /* LV_CONF_H */
#endif /* #if 1 */
