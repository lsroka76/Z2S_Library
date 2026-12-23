// ============================================================================
// Z2S TFT - small animations: bars and the thermostat arc glide to a new
// value, the alert banner slides in, icons of Lua blocks pulse, blink or
// spin. UI task only.
//
// Every frame is drawn and sent by the UI task, which preempts Lua on core 1.
// So the endless animations (icons) move small areas only, at most
// ANIM_ICONS at a time and at the 50 ms tick, not at the 20 ms refresh. They
// rest while the display is dimmed or asleep and under a full-screen view.
// ============================================================================

#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

#include "tft_ui_internal.h"
#include "tft_pages.h"

namespace tftui {

namespace {

constexpr uint32_t GLIDE_MS   = 300;
constexpr uint32_t SLIDE_MS   = 250;
constexpr uint8_t  ANIM_ICONS = 4;

constexpr uint32_t PULSE_MS   = 1600;    // full -> faint -> full
constexpr int32_t  PULSE_LOW  = 70;      // faintest opacity, 0..255
constexpr uint32_t BLINK_MS   = 1000;
constexpr uint32_t BLINK_ON   = 600;
constexpr uint32_t SPIN_MS    = 2000;    // one turn

struct IconAnim {
  lv_obj_t* obj  = nullptr;
  uint8_t   kind = TFT_LP_ANIM_NONE;
  bool      image = false;               // else a font symbol (label)
  int32_t   last = 0;                    // opacity or angle drawn last
};

IconAnim s_icons[ANIM_ICONS];
int32_t  s_arc_end = 0;                  // where the arc glide ends, degrees

int32_t restValue(uint8_t kind) { return (kind == TFT_LP_ANIM_SPIN) ? 0 : LV_OPA_COVER; }

// Opacity (pulse, blink) or angle in 0.1 degrees (spin). All icons share the
// clock, so a block drawn again by z2s.tft_set() goes on where it was.
int32_t valueAt(uint8_t kind, uint32_t now) {
  switch (kind) {
    case TFT_LP_ANIM_PULSE: {
      const int32_t deg = static_cast<int32_t>((now % PULSE_MS) * 360U / PULSE_MS);
      const int32_t c = lv_trigo_cos(static_cast<int16_t>(deg)) + LV_TRIGO_SIN_MAX;  // 0..2 * MAX
      return PULSE_LOW + (LV_OPA_COVER - PULSE_LOW) * c / (2 * LV_TRIGO_SIN_MAX);
    }
    case TFT_LP_ANIM_BLINK:
      return (now % BLINK_MS < BLINK_ON) ? LV_OPA_COVER : LV_OPA_TRANSP;
    default:
      return static_cast<int32_t>((now % SPIN_MS) * 3600U / SPIN_MS);
  }
}

void apply(IconAnim& a, int32_t v) {
  if (v == a.last) return;
  a.last = v;
  if (a.kind != TFT_LP_ANIM_SPIN) lv_obj_set_style_opa(a.obj, static_cast<lv_opa_t>(v), 0);
  else if (a.image)               lv_image_set_rotation(a.obj, v);
  else                            lv_obj_set_style_transform_rotation(a.obj, v, 0);
}

void iconDeletedCb(lv_event_t* e) {
  const lv_obj_t* o = lv_event_get_target_obj(e);
  for (IconAnim& a : s_icons) if (a.obj == o) a = IconAnim();
}

void arcCb(void* arc, int32_t deg) { lv_arc_set_end_angle(static_cast<lv_obj_t*>(arc), deg); }
void yCb(void* obj, int32_t y)     { lv_obj_set_y(static_cast<lv_obj_t*>(obj), y); }

}  // namespace

bool animOn() {
  return !(layout().display.flags & TFT_DISP_FLAG_NO_ANIM) && powerIsActive();
}

// ---------------------------------------------------------------------------
// Values
// ---------------------------------------------------------------------------
void barGlide(lv_obj_t* bar, int32_t v, bool glide) {
  if (lv_bar_get_value(bar) == v) return;          // the end value during a glide
  glide = glide && animOn();
  if (glide) lv_obj_set_style_anim_duration(bar, GLIDE_MS, 0);
  lv_bar_set_value(bar, v, glide ? LV_ANIM_ON : LV_ANIM_OFF);
}

void barGlideStop(lv_obj_t* bar) {
  lv_bar_set_value(bar, lv_bar_get_value(bar), LV_ANIM_OFF);
}

// lv_arc has no animation of its own. The value changes at once, so reading
// it back stays right; only the drawn angle follows.
void arcGlide(lv_obj_t* arc, int32_t v, bool glide) {
  if (lv_arc_get_value(arc) == v) {
    if (!glide) arcGlideStop(arc);
    return;
  }
  const int32_t from = static_cast<int32_t>(lv_arc_get_angle_end(arc));
  lv_anim_delete(arc, arcCb);
  lv_arc_set_value(arc, v);
  if (!glide || !animOn()) return;

  const int32_t start = static_cast<int32_t>(lv_arc_get_angle_start(arc));
  s_arc_end = static_cast<int32_t>(lv_arc_get_angle_end(arc));
  // the scale runs through 0 degrees: count on from its start
  auto unwrap = [start](int32_t deg) { return deg < start ? deg + 360 : deg; };
  lv_arc_set_end_angle(arc, from);
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, arc);
  lv_anim_set_exec_cb(&a, arcCb);
  lv_anim_set_values(&a, unwrap(from), unwrap(s_arc_end));
  lv_anim_set_duration(&a, GLIDE_MS);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
  lv_anim_start(&a);
}

void arcGlideStop(lv_obj_t* arc) {
  if (lv_anim_delete(arc, arcCb)) lv_arc_set_end_angle(arc, s_arc_end);
}

// ---------------------------------------------------------------------------
// Slide in from above the screen
// ---------------------------------------------------------------------------
void slideIn(lv_obj_t* obj, int32_t y) {
  lv_anim_delete(obj, yCb);
  if (!animOn()) { lv_obj_set_y(obj, y); return; }
  lv_obj_update_layout(obj);
  const int32_t from = -lv_obj_get_height(obj);
  lv_obj_set_y(obj, from);
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, obj);
  lv_anim_set_exec_cb(&a, yCb);
  lv_anim_set_values(&a, from, y);
  lv_anim_set_duration(&a, SLIDE_MS);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
  lv_anim_start(&a);
}

// ---------------------------------------------------------------------------
// Icons of Lua blocks
// ---------------------------------------------------------------------------
void iconAnimate(lv_obj_t* obj, uint8_t kind, bool image) {
  if (kind == TFT_LP_ANIM_NONE || kind >= TFT_LP_ANIM_COUNT) return;
  for (IconAnim& a : s_icons) {
    if (a.obj) continue;
    a.obj   = obj;
    a.kind  = kind;
    a.image = image;
    a.last  = restValue(kind);
    lv_obj_add_event_cb(obj, iconDeletedCb, LV_EVENT_DELETE, nullptr);
    if (animOn()) apply(a, valueAt(kind, lv_tick_get()));   // no flash at rest after a redraw
    return;
  }
}

void animTick50ms() {
  const bool     run = animOn() && !modalIsOpen() && !otaViewIsOpen();
  const uint32_t now = lv_tick_get();
  for (IconAnim& a : s_icons) {
    if (a.obj) apply(a, run ? valueAt(a.kind, now) : restValue(a.kind));
  }
}

}  // namespace tftui

#endif  // USE_TFT_DISPLAY
