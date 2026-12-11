#include "tft_driver.h"

#if defined(USE_TFT_DISPLAY) && !defined(TFT_HOST_SIM)

#include <Arduino.h>
#include <stdio.h>
#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <esp_private/esp_gpio_reserve.h>

#include <lvgl.h>
#include "tft_lgfx.h"
#include "tft_fonts.h"

#if !TFT_BRINGUP_TEST_MODE
  #include "tft_ui.h"
#endif

// ============================================================================
// Static Allocations (Zero Runtime Heap Outside LVGL's Isolated PSRAM Pool)
// ============================================================================
static constexpr uint16_t    DRAW_BUF_LINES  = 20;
static constexpr size_t      DRAW_BUF_BYTES  = TFT_HOR_RES * DRAW_BUF_LINES * sizeof(uint16_t); // 19,200 B each
static constexpr uint32_t    UI_TASK_STACK_B = 8192;
static constexpr UBaseType_t UI_TASK_PRIO    = 2;
static constexpr BaseType_t  UI_TASK_CORE    = 1;
static constexpr size_t      CMD_QUEUE_LEN   = 12;

// Internal DMA-capable SRAM double-buffers (38.4 KB total)
alignas(16) DMA_ATTR static uint8_t s_draw_buf1[DRAW_BUF_BYTES];
alignas(16) DMA_ATTR static uint8_t s_draw_buf2[DRAW_BUF_BYTES];

// Static FreeRTOS Task & Queue storage (ESP-IDF: stack depth in bytes)
static StaticTask_t  s_ui_task_tcb;
static StackType_t   s_ui_task_stack[UI_TASK_STACK_B];
static TaskHandle_t  s_ui_task_handle = nullptr;

static StaticQueue_t s_cmd_queue_cb;
static uint8_t       s_cmd_queue_storage[CMD_QUEUE_LEN * sizeof(TftUiCommand)];
static QueueHandle_t s_cmd_queue = nullptr;

// Static hardware & LVGL handles (owned exclusively by the UI task)
static Z2S_LGFX      s_tft;
static lv_display_t* s_disp  = nullptr;
static lv_indev_t*   s_indev = nullptr;
static uint8_t       s_cur_rotation = 1;

// Lock-free cross-core signaling (256 channels = 8 x 32-bit atomic masks)
static std::atomic<uint32_t> s_dirty_mask[8];
static std::atomic<bool>     s_reload_layout{false};
static std::atomic<bool>     s_wake_request{false};
static std::atomic<uint8_t>  s_req_bl_pct{0xFF}; // 0xFF = no external override pending

#if TFT_BRINGUP_TEST_MODE
static uint16_t  s_dbg_tx       = 0;
static uint16_t  s_dbg_ty       = 0;
static bool      s_dbg_down     = false;
static lv_obj_t* s_dbg_dot      = nullptr;
static lv_obj_t* s_dbg_lbl_xy   = nullptr;
static lv_obj_t* s_dbg_lbl_mem  = nullptr;
static lv_obj_t* s_dbg_lbl_bl   = nullptr;
#endif

// ============================================================================
// Perceptual Quadratic Gamma PWM Backlight Helper (UI task only)
// ============================================================================
void tftDriverApplyBacklightPct(uint8_t pct) {
  if (pct > 100U) pct = 100U;
  const uint8_t duty = (pct == 0U)
      ? 0U
      : static_cast<uint8_t>(2U + (static_cast<uint32_t>(pct) * pct * 253U) / 10000U);
  s_tft.setBrightness(duty);
}

void tftDriverSetRotation(uint8_t rotation) {
  rotation &= 0x03;
  if (rotation == s_cur_rotation) return;
  s_cur_rotation = rotation;
  if (s_tft.getStartCount() > 0) {
    s_tft.waitDMA();
    s_tft.endWrite();
  }
  s_tft.setRotation(s_cur_rotation);
  lv_obj_invalidate(lv_screen_active());
}

// ============================================================================
// LVGL v9 Callbacks
// ============================================================================
static uint32_t lvTickCb() {
  return static_cast<uint32_t>(esp_timer_get_time() / 1000ULL);
}

static void lvFlushCb(lv_display_t* disp, const lv_area_t* area, uint8_t* px_map) {
  const uint32_t w = static_cast<uint32_t>(area->x2 - area->x1 + 1);
  const uint32_t h = static_cast<uint32_t>(area->y2 - area->y1 + 1);

  if (s_tft.getStartCount() == 0) {
    s_tft.startWrite();
  }

  // Wait only for the previous strip's DMA before starting the new strip
  if (s_tft.dmaBusy()) {
    s_tft.waitDMA();
  }

  // Zero-copy DMA: LVGL rendered native RGB565_SWAPPED -> cast to lgfx::swap565_t*
  s_tft.pushImageDMA(
      area->x1, area->y1, w, h,
      reinterpret_cast<const lgfx::swap565_t*>(px_map));

  // Immediately allow LVGL to render the next strip into the alternate buffer
  lv_display_flush_ready(disp);
}

// ============================================================================
// Touch diagnostics (UI task only)
// ============================================================================
static TftTouchInfo s_touch_info;
static bool         s_touch_was_down = false;

static void touchProbe() {
  // The panel was reset in s_tft.init(); FT6336U needs ~300 ms to boot
  vTaskDelay(pdMS_TO_TICKS(300));
  TftTouchInfo& t = s_touch_info;
  t.use_int = TFT_TOUCH_USE_INT;
  auto rd = [](uint8_t reg, uint8_t& out) -> bool {
    auto r = lgfx::i2c::readRegister8(TOUCH_I2C_PORT, TOUCH_I2C_ADDR, reg, TFT_TOUCH_I2C_FREQ);
    if (!r.has_value()) return false;
    out = r.value();
    return true;
  };
#if TFT_TOUCH_THRESHOLD > 0
  lgfx::i2c::writeRegister8(TOUCH_I2C_PORT, TOUCH_I2C_ADDR, 0x80,
                            TFT_TOUCH_THRESHOLD, 0, TFT_TOUCH_I2C_FREQ);
#endif
#if TFT_TOUCH_KEEP_ACTIVE
  lgfx::i2c::writeRegister8(TOUCH_I2C_PORT, TOUCH_I2C_ADDR, 0x86, 0x00, 0,
                            TFT_TOUCH_I2C_FREQ);
#endif
  t.chip_ok = rd(0xA3, t.chip_id);
  if (t.chip_ok) {
    rd(0xA6, t.firmware);
    rd(0xA8, t.vendor_id);
    rd(0xA4, t.g_mode);
    rd(0x80, t.threshold);
    rd(0x88, t.rate_active);
    rd(0x86, t.ctrl);
    log_i("[TFT] touch FT%02X fw 0x%02X vendor 0x%02X mode %u ctrl %u threshold %u "
          "period %u, %s, I2C %lu Hz",
          t.chip_id, t.firmware, t.vendor_id, t.g_mode, t.ctrl, t.threshold,
          t.rate_active, t.use_int ? "INT gated" : "I2C polled",
          (unsigned long)TFT_TOUCH_I2C_FREQ);
  } else {
    log_e("[TFT] touch controller not found (I2C port %d, addr 0x%02X, SDA %d SCL %d)",
          TOUCH_I2C_PORT, TOUCH_I2C_ADDR, TOUCH_PIN_SDA, TOUCH_PIN_SCL);
  }
}

void tftDriverTouchInfo(TftTouchInfo& out) {
  out = s_touch_info;
}

static void lvTouchReadCb(lv_indev_t* /*indev*/, lv_indev_data_t* data) {
  uint16_t tx = 0;
  uint16_t ty = 0;
  bool raw_pressed = s_tft.getTouch(&tx, &ty);

  // A failed I2C read reports "no touch". One such poll inside a press would
  // give LVGL a release + new press (lost click, or a long press cut short),
  // so a press ends only after two "no touch" polls in a row (+20 ms).
  static uint16_t s_hold_x = 0, s_hold_y = 0;
  static uint8_t  s_miss   = 0;
  if (raw_pressed) {
    if (s_miss == 1) s_touch_info.glitches++;
    s_miss = 0;
    s_hold_x = tx;
    s_hold_y = ty;
  } else if (s_touch_was_down && s_miss == 0) {
    s_miss = 1;
    raw_pressed = true;
    tx = s_hold_x;
    ty = s_hold_y;
  } else {
    s_miss = 2;
  }

  if (raw_pressed) {
    s_touch_info.last_x = static_cast<int16_t>(tx);
    s_touch_info.last_y = static_cast<int16_t>(ty);
  }
  s_touch_info.down = raw_pressed;
  const bool down_edge = raw_pressed && !s_touch_was_down;
  if (down_edge) s_touch_info.presses++;
  s_touch_was_down = raw_pressed;

#if TFT_BRINGUP_TEST_MODE
  s_dbg_down = raw_pressed;
  if (raw_pressed) {
    s_dbg_tx = tx;
    s_dbg_ty = ty;
  }
  const bool pass = raw_pressed;
#else
  // Power state machine: a tap that wakes the screen from SLEEP is swallowed
  const bool pass = tftUiFilterTouch(raw_pressed);
#endif

  if (down_edge) {
    if (pass) s_touch_info.passed++;
    log_d("[TFT] touch down x=%u y=%u %s", (unsigned)tx, (unsigned)ty, pass ? "" : "(wake only)");
  }

  if (pass) {
    data->state   = LV_INDEV_STATE_PRESSED;
    data->point.x = static_cast<int32_t>(tx);
    data->point.y = static_cast<int32_t>(ty);
  } else {
    data->state = LV_INDEV_STATE_RELEASED;
  }
}

// ============================================================================
// Bring-Up Self-Test Screen (Drop 1: Colors, Touch Crosshair, PWM, Pool Stats)
// ============================================================================
#if TFT_BRINGUP_TEST_MODE
static void bringupSliderCb(lv_event_t* e) {
  lv_obj_t* sl = lv_event_get_target_obj(e);
  const int32_t pct = lv_slider_get_value(sl);
  tftDriverApplyBacklightPct(static_cast<uint8_t>(pct));
  if (s_dbg_lbl_bl) {
    char buf[24];
    snprintf(buf, sizeof(buf), "Backlight: %ld%%", static_cast<long>(pct));
    lv_label_set_text(s_dbg_lbl_bl, buf);
  }
}

static void bringupFlipRotCb(lv_event_t* /*e*/) {
  tftDriverSetRotation((s_cur_rotation == 1) ? 3 : 1);
}

static void bringupTimerCb(lv_timer_t* /*timer*/) {
  static uint8_t mem_div = 0;

  if (s_dbg_dot) {
    if (s_dbg_down) {
      lv_obj_set_pos(s_dbg_dot, static_cast<int32_t>(s_dbg_tx) - 8,
                     static_cast<int32_t>(s_dbg_ty) - 8);
      lv_obj_remove_flag(s_dbg_dot, LV_OBJ_FLAG_HIDDEN);
    } else {
      lv_obj_add_flag(s_dbg_dot, LV_OBJ_FLAG_HIDDEN);
    }
  }

  if (s_dbg_lbl_xy) {
    char buf[48];
    snprintf(buf, sizeof(buf), "Touch: %s  X=%u  Y=%u  Rot=%u",
             s_dbg_down ? "DOWN" : "UP  ",
             static_cast<unsigned>(s_dbg_tx),
             static_cast<unsigned>(s_dbg_ty),
             static_cast<unsigned>(s_cur_rotation));
    lv_label_set_text(s_dbg_lbl_xy, buf);
  }

  if (++mem_div >= 10U) { // Update memory stats every 500 ms
    mem_div = 0;
    if (s_dbg_lbl_mem) {
      lv_mem_monitor_t mon{};
      lv_mem_monitor(&mon);
      char buf[112];
      snprintf(buf, sizeof(buf),
               "LVGL Pool: %u%% used (%lu / %lu B)  |  Free SRAM: %lu KB  |  PSRAM: %lu KB",
               static_cast<unsigned>(mon.used_pct),
               static_cast<unsigned long>(mon.total_size - mon.free_size),
               static_cast<unsigned long>(mon.total_size),
               static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024U),
               static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024U));
      lv_label_set_text(s_dbg_lbl_mem, buf);
    }
  }
}

static void buildBringupScreen() {
  lv_obj_t* scr = lv_screen_active();
  lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_color(scr, lv_color_hex(0x10141A), 0);

  // Header
  lv_obj_t* title = lv_label_create(scr);
  lv_label_set_text(title, "Z2S ST7796 + FT6336U Bring-Up Test (480x320) zażółć");
  lv_obj_set_style_text_color(title, lv_color_hex(0xFFFFFF), 0);
  lv_obj_set_style_text_font(title, &z2s_font_16, 0);
  lv_obj_set_pos(title, 12, 10);

  // Color verification swatches (check invert & rgb_order visually)
  static constexpr uint32_t SWATCH_HEX[4] = { 0xFF0000, 0x00FF00, 0x0000FF, 0xFFFFFF };
  static constexpr const char* SWATCH_TXT[4] = { "RED", "GREEN", "BLUE", "WHITE" };
  for (uint8_t i = 0; i < 4; ++i) {
    lv_obj_t* sw = lv_obj_create(scr);
    lv_obj_set_pos(sw, 12 + i * 116, 42);
    lv_obj_set_size(sw, 108, 48);
    lv_obj_remove_flag(sw, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(sw, lv_color_hex(SWATCH_HEX[i]), 0);
    lv_obj_set_style_border_width(sw, 0, 0);
    lv_obj_set_style_radius(sw, 6, 0);

    lv_obj_t* sl = lv_label_create(sw);
    lv_label_set_text(sl, SWATCH_TXT[i]);
    lv_obj_set_style_text_color(sl, lv_color_hex(i == 3 || i == 1 ? 0x000000 : 0xFFFFFF), 0);
    lv_obj_center(sl);
  }

  // Live touch coordinates
  s_dbg_lbl_xy = lv_label_create(scr);
  lv_obj_set_style_text_font(s_dbg_lbl_xy, &z2s_font_22, 0);
  lv_obj_set_style_text_color(s_dbg_lbl_xy, lv_color_hex(0x38BDF8), 0);
  lv_obj_set_pos(s_dbg_lbl_xy, 12, 108);
  lv_label_set_text(s_dbg_lbl_xy, "Touch anywhere to test FT6336U...");

  // Backlight PWM slider
  s_dbg_lbl_bl = lv_label_create(scr);
  lv_obj_set_style_text_font(s_dbg_lbl_bl, &z2s_font_16, 0);
  lv_obj_set_style_text_color(s_dbg_lbl_bl, lv_color_hex(0xE2E8F0), 0);
  lv_obj_set_pos(s_dbg_lbl_bl, 12, 152);
  lv_label_set_text(s_dbg_lbl_bl, "Backlight: 85%");

  lv_obj_t* sl = lv_slider_create(scr);
  lv_obj_set_pos(sl, 16, 184);
  lv_obj_set_size(sl, 310, 24);
  lv_slider_set_range(sl, 5, 100);
  lv_slider_set_value(sl, 85, LV_ANIM_OFF);
  lv_obj_set_style_pad_all(sl, 8, LV_PART_KNOB);
  lv_obj_add_event_cb(sl, bringupSliderCb, LV_EVENT_VALUE_CHANGED, nullptr);

  // Flip rotation button (1 <-> 3)
  lv_obj_t* btn_rot = lv_button_create(scr);
  lv_obj_set_pos(btn_rot, 348, 174);
  lv_obj_set_size(btn_rot, 120, 44);
  lv_obj_add_event_cb(btn_rot, bringupFlipRotCb, LV_EVENT_CLICKED, nullptr);
  lv_obj_t* lr = lv_label_create(btn_rot);
  lv_label_set_text(lr, "Flip 180°");
  lv_obj_center(lr);

  // Memory telemetry footer
  s_dbg_lbl_mem = lv_label_create(scr);
  lv_obj_set_style_text_color(s_dbg_lbl_mem, lv_color_hex(0x94A3B8), 0);
  lv_obj_set_pos(s_dbg_lbl_mem, 12, 286);
  lv_label_set_text(s_dbg_lbl_mem, "Measuring memory...");

  // Floating touch tracking dot on top layer
  s_dbg_dot = lv_obj_create(lv_layer_top());
  lv_obj_set_size(s_dbg_dot, 16, 16);
  lv_obj_remove_flag(s_dbg_dot, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_radius(s_dbg_dot, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(s_dbg_dot, lv_color_hex(0xFACC15), 0);
  lv_obj_set_style_border_width(s_dbg_dot, 0, 0);
  lv_obj_add_flag(s_dbg_dot, LV_OBJ_FLAG_HIDDEN);

  lv_timer_create(bringupTimerCb, 50, nullptr);
}
#else
// ============================================================================
// Dashboard sync timer (50 ms tick on the UI task)
// ============================================================================
static void uiSyncTimerCb(lv_timer_t* /*timer*/) {
  // 1. Optional direct backlight override from another task
  const uint8_t req_bl = s_req_bl_pct.exchange(0xFF, std::memory_order_acq_rel);
  if (req_bl <= 100U) {
    tftDriverApplyBacklightPct(req_bl);
  }

  // 2. Wake request (pairing, alerts)
  if (s_wake_request.exchange(false, std::memory_order_acq_rel)) {
    tftUiWake();
  }

  // 3. Web editor saved a new layout: rotation + rebuild, on this task only
  if (s_reload_layout.exchange(false, std::memory_order_acq_rel)) {
    TftDisplaySettings d;
    tftConfigCopyDisplayOut(d);
    tftDriverSetRotation(d.rotation);
    tftUiReloadLayout();
  }

  // 4. Explicit channel dirty bits
  for (uint8_t word = 0; word < 8; ++word) {
    uint32_t bits = s_dirty_mask[word].exchange(0, std::memory_order_acq_rel);
    while (bits != 0) {
      const uint8_t bit = static_cast<uint8_t>(__builtin_ctz(bits));
      bits &= (bits - 1U);
      tftUiOnChannelDirty(static_cast<uint8_t>((word << 5) | bit));
    }
  }

  // 5. Power state machine, 250 ms poll of on-screen channels, 1 s clocks
  tftUiTick50ms();
}
#endif // TFT_BRINGUP_TEST_MODE

// ============================================================================
// Dedicated LVGL Task (Pinned to Core 1)
// ============================================================================
static void tftUiTask(void* /*arg*/) {
  touchProbe();
#if TFT_BRINGUP_TEST_MODE
  buildBringupScreen();
#else
  tftUiInit(s_disp);
  lv_timer_create(uiSyncTimerCb, 50, nullptr);
#endif

  for (;;) {
    uint32_t wait_ms = lv_timer_handler();

    // Wait for final DMA strip of the frame and release SPI CS cleanly
    if (s_tft.getStartCount() > 0) {
      s_tft.waitDMA();
      s_tft.endWrite();
    }

    if (wait_ms < 5U)  wait_ms = 5U;
    if (wait_ms > 20U) wait_ms = 20U;
    vTaskDelay(pdMS_TO_TICKS(wait_ms));
  }
}

// ============================================================================
// Public API Implementation
// ============================================================================
bool tftDriverBegin(uint8_t rotation, uint8_t active_brightness_pct) {
  if (s_ui_task_handle != nullptr) return true;

  // Verify PSRAM headroom before lv_init() allocates its fixed 256 KB pool
  if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < (300U * 1024U)) {
    log_e("TFT init aborted: insufficient PSRAM");
    return false;
  }

  for (uint8_t i = 0; i < 8; ++i) {
    s_dirty_mask[i].store(0, std::memory_order_relaxed);
  }

  if (!s_tft.init()) {
    log_e("TFT LovyanGFX init failed");
    return false;
  }

  // From now on the gateway's own pin checks refuse the display pins
  esp_gpio_reserve(TFT_GPIO_MASK);

  s_cur_rotation = rotation & 0x03;
  s_tft.setRotation(s_cur_rotation);
  s_tft.setColorDepth(16);
  s_tft.fillScreen(TFT_BLACK);
  tftDriverApplyBacklightPct(active_brightness_pct);

  s_cmd_queue = xQueueCreateStatic(
      CMD_QUEUE_LEN, sizeof(TftUiCommand), s_cmd_queue_storage, &s_cmd_queue_cb);
  if (!s_cmd_queue) return false;

  lv_init();
  lv_tick_set_cb(lvTickCb);

  s_disp = lv_display_create(TFT_HOR_RES, TFT_VER_RES);
  if (!s_disp) return false;

  lv_display_set_color_format(s_disp, LV_COLOR_FORMAT_RGB565_SWAPPED);
  lv_display_set_flush_cb(s_disp, lvFlushCb);
  lv_display_set_buffers(
      s_disp,
      s_draw_buf1,
      s_draw_buf2,
      DRAW_BUF_BYTES,
      LV_DISPLAY_RENDER_MODE_PARTIAL);

  s_indev = lv_indev_create();
  if (!s_indev) return false;
  lv_indev_set_type(s_indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(s_indev, lvTouchReadCb);
  lv_indev_set_display(s_indev, s_disp);

  s_ui_task_handle = xTaskCreateStaticPinnedToCore(
      tftUiTask,
      "tft_ui",
      UI_TASK_STACK_B,
      nullptr,
      UI_TASK_PRIO,
      s_ui_task_stack,
      &s_ui_task_tcb,
      UI_TASK_CORE);

  log_i("TFT driver started (ST7796 480x320, rot=%u, bringup=%d)",
        static_cast<unsigned>(s_cur_rotation), TFT_BRINGUP_TEST_MODE);
  return (s_ui_task_handle != nullptr);
}

bool tftDriverIsRunning() {
  return s_ui_task_handle != nullptr;
}

void tftMarkChannelDirty(uint8_t channel_id) {
  s_dirty_mask[channel_id >> 5].fetch_or(1UL << (channel_id & 31U),
                                         std::memory_order_release);
}

void tftRequestLayoutReload() {
  s_reload_layout.store(true, std::memory_order_release);
}

void tftRequestWake() {
  s_wake_request.store(true, std::memory_order_release);
}

void tftSetBacklightPct(uint8_t pct) {
  if (pct > 100U) pct = 100U;
  s_req_bl_pct.store(pct, std::memory_order_release);
}

bool tftPushCommand(const TftUiCommand& cmd) {
  if (!s_cmd_queue) return false;
  return xQueueSend(s_cmd_queue, &cmd, 0) == pdTRUE;
}

bool tftPopCommand(TftUiCommand& out_cmd) {
  if (!s_cmd_queue) return false;
  return xQueueReceive(s_cmd_queue, &out_cmd, 0) == pdTRUE;
}

#endif // USE_TFT_DISPLAY && !TFT_HOST_SIM
