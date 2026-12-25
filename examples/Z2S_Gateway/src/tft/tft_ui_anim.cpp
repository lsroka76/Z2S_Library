// ============================================================================
// Z2S TFT - small animations: bars and the thermostat arc glide to a new
// value, the alert banner slides in, icons of Lua blocks pulse, blink, spin
// or show their weather. UI task only.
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
#include "tft_icons.h"

namespace tftui {

namespace {

constexpr uint32_t GLIDE_MS   = 300;
constexpr uint32_t SLIDE_MS   = 250;
constexpr uint8_t  ANIM_ICONS = 10;      // on a page, of these
constexpr uint8_t  FULL_ICONS = 4;       // redrawn as a whole: pulse, blink, spin

constexpr uint32_t PULSE_MS   = 1600;    // full -> faint -> full
constexpr int32_t  PULSE_LOW  = 70;      // faintest opacity, 0..255
constexpr uint32_t BLINK_MS   = 1000;
constexpr uint32_t BLINK_ON   = 600;
constexpr uint32_t SPIN_MS    = 2000;    // one turn

// ---------------------------------------------------------------------------
// Weather: the image is put together from its parts, drawn in this order.
// Rain and snow start behind the cloud. Lengths are units of the 128 unit
// drawing, of which an icon shows ICON_UNITS.
// ---------------------------------------------------------------------------
constexpr int32_t ICON_UNITS    = 104;
constexpr uint8_t PART_WHOLE    = 0xFF;  // the image itself
constexpr uint8_t WEATHER_PARTS = 7;

constexpr uint32_t TURN_MS  = 12000;     // the sun, one turn
constexpr uint32_t TURN_STEP_MS = 100;
constexpr uint32_t ROCK_MS  = 5000;      // the moon, there and back
constexpr int32_t  ROCK_DEG = 6;
constexpr uint32_t FALL_MS  = 1000;
constexpr uint32_t FLOAT_MS = 2800;      // a snowflake
constexpr int32_t  FALL_FROM = -8, FALL_TO = 18;
constexpr uint32_t SWAY_MS  = 6000;      // clouds, fog, wind
constexpr uint32_t FLASH_MS = 3000;

enum Move : uint8_t { M_STILL, M_TURN, M_ROCK, M_FALL, M_FLOAT, M_SWAY, M_FLASH };

struct WeatherPart {
  uint8_t part;                          // TftIconPartId or PART_WHOLE
  uint8_t move;
  int8_t  dx, dy;                        // from the place in the drawing
  int8_t  arg;                           // phase in 1/100, or how far it sways
};

struct Weather {
  uint16_t    icon;
  WeatherPart parts[WEATHER_PARTS];      // up to the first empty one
};

#define W_SUN    {TFT_PART_SUN, M_TURN, 0, 0, 0}
#define W_MOON   {TFT_PART_MOON, M_ROCK, 0, 0, 0}
#define W_CLOUD  {TFT_PART_CLOUD, M_STILL, 0, 0, 0}
#define W_THREE(p, m) {p, m, -12, 0, 0}, {p, m, 0, 0, 40}, {p, m, 12, 0, 75}
#define W_RAIN   W_THREE(TFT_PART_DROP, M_FALL)
#define W_SNOW   {TFT_PART_FLAKE, M_FLOAT, -15, 0, 0}, {TFT_PART_FLAKE, M_FLOAT, 0, 0, 40}, \
                 {TFT_PART_FLAKE, M_FLOAT, 15, 0, 75}

constexpr Weather WEATHER[] = {
  {TFT_ICON_CLEAR_DAY,          {{PART_WHOLE, M_TURN, 0, 0, 0}}},
  {TFT_ICON_CLEAR_NIGHT,        {{PART_WHOLE, M_ROCK, 0, 0, 0}}},
  {TFT_ICON_PARTLY_DAY,         {W_SUN, {TFT_PART_CLOUD, M_SWAY, 0, 0, 3}}},
  {TFT_ICON_PARTLY_NIGHT,       {W_MOON, {TFT_PART_CLOUD, M_SWAY, 0, 0, 3}}},
  {TFT_ICON_CLOUDY,             {{TFT_PART_CLOUD_BACK, M_SWAY, 0, 0, 4}, {TFT_PART_CLOUD, M_SWAY, 0, 0, -3}}},
  {TFT_ICON_FOG,                {W_CLOUD, {TFT_PART_FOG_LINE, M_SWAY, 0, 0, 7},
                                 {TFT_PART_FOG_LINE, M_SWAY, 0, 8, -7}}},
  {TFT_ICON_DRIZZLE,            {W_THREE(TFT_PART_DROP_SHORT, M_FALL), W_CLOUD}},
  {TFT_ICON_RAIN,               {W_RAIN, W_CLOUD}},
  {TFT_ICON_SLEET,              {W_SNOW, {TFT_PART_DROP_SHORT, M_FALL, -7, 0, 20},
                                 {TFT_PART_DROP_SHORT, M_FALL, 7, 0, 70}, W_CLOUD}},
  {TFT_ICON_SNOW,               {W_SNOW, W_CLOUD}},
  {TFT_ICON_SHOWERS_DAY,        {W_SUN, W_RAIN, W_CLOUD}},
  {TFT_ICON_SHOWERS_NIGHT,      {W_MOON, W_RAIN, W_CLOUD}},
  {TFT_ICON_SNOW_SHOWERS_DAY,   {W_SUN, W_SNOW, W_CLOUD}},
  {TFT_ICON_SNOW_SHOWERS_NIGHT, {W_MOON, W_SNOW, W_CLOUD}},
  {TFT_ICON_THUNDER,            {W_RAIN, W_CLOUD, {TFT_PART_BOLT, M_FLASH, 0, 0, 0}}},
  {TFT_ICON_HAIL,               {W_THREE(TFT_PART_HAIL, M_FALL), W_CLOUD}},
  {TFT_ICON_WIND,               {{TFT_PART_WIND_UPPER, M_SWAY, 0, 0, 5}, {TFT_PART_WIND_LOWER, M_SWAY, 0, 0, -5}}},
};

#undef W_SUN
#undef W_MOON
#undef W_CLOUD
#undef W_THREE
#undef W_RAIN
#undef W_SNOW

struct PartPos {
  int8_t   x = 0, y = 0;                 // px in the icon
  lv_opa_t opa = LV_OPA_COVER;
  int16_t  rot = 0;                      // 0.1 degrees
  bool operator==(const PartPos& o) const {
    return x == o.x && y == o.y && opa == o.opa && rot == o.rot;
  }
};

struct IconAnim {
  lv_obj_t*      obj  = nullptr;
  uint8_t        kind = TFT_LP_ANIM_NONE;
  bool           image = false;          // else a font symbol (label)
  bool           run  = false;           // weather: the parts are shown, not the image
  int32_t        last = 0;               // opacity or angle drawn last
  const Weather* weather = nullptr;
  PartPos        pos[WEATHER_PARTS];     // drawn last
};

IconAnim s_icons[ANIM_ICONS];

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

bool partUsed(const IconAnim& a, uint8_t i) {
  return i < WEATHER_PARTS && a.weather->parts[i].part != TFT_PART_NONE;
}

IconPart partOf(const IconAnim& a, uint8_t i) {
  const uint8_t p = a.weather->parts[i].part;
  if (p != PART_WHOLE) return iconPart(p, lv_obj_get_width(a.obj));
  return {static_cast<const lv_image_dsc_t*>(lv_image_get_src(a.obj)), 0, 0};
}

PartPos partAt(const IconAnim& a, uint8_t i, uint32_t now) {
  const WeatherPart& w = a.weather->parts[i];
  const IconPart     p = partOf(a, i);
  const int32_t      size = lv_obj_get_width(a.obj);
  int32_t x = w.dx * 256, y = w.dy * 256;                      // 1/256 units
  PartPos r;
  // 0..1023 through the period; parts of a kind follow each other
  auto phase = [&](uint32_t period) {
    return static_cast<int32_t>((now + period * w.arg / 100U) % period * 1024U / period);
  };
  auto wave = [](int32_t ph) { return lv_trigo_sin(static_cast<int16_t>(ph * 360 / 1024)); };
  auto fade = [&r](int32_t ph) { if (ph > 820) r.opa = static_cast<lv_opa_t>((1023 - ph) * 255 / 203); };
  switch (w.move) {
    case M_TURN:
      r.rot = static_cast<int16_t>(now % TURN_MS / TURN_STEP_MS * (3600U * TURN_STEP_MS / TURN_MS));
      break;
    case M_ROCK: {
      const int32_t s = wave(static_cast<int32_t>(now % ROCK_MS * 1024U / ROCK_MS));
      r.rot = static_cast<int16_t>((s * ROCK_DEG / (LV_TRIGO_SIN_MAX / 10) + 3600) / 10 * 10 % 3600);
      break;
    }
    case M_FALL: {
      const int32_t ph = phase(FALL_MS), f = (ph + ph * ph / 1024) / 2;      // gathers speed
      y += (FALL_FROM * 256) + (FALL_TO - FALL_FROM) * f / 4;
      fade(ph);
      break;
    }
    case M_FLOAT: {
      const int32_t ph = phase(FLOAT_MS);
      y += (FALL_FROM * 256) + (FALL_TO - FALL_FROM) * ph / 4;
      x += wave(ph) * 2 / (LV_TRIGO_SIN_MAX / 256);
      fade(ph);
      break;
    }
    case M_SWAY:
      x += wave(static_cast<int32_t>(now % SWAY_MS * 1024U / SWAY_MS)) * w.arg / (LV_TRIGO_SIN_MAX / 256);
      break;
    case M_FLASH: {
      const uint32_t t = now % FLASH_MS;                       // two quick flashes
      if ((t >= 1500 && t < 1700) || (t >= 1900 && t < 2300)) r.opa = LV_OPA_20;
      break;
    }
    default: break;
  }
  auto px = [size](int32_t v) {                                // rounded, also below 0
    const int32_t d = ICON_UNITS * 256;
    return (v * size + d / 2 + d * 256) / d - 256;
  };
  r.x = static_cast<int8_t>(p.x + px(x));
  r.y = static_cast<int8_t>(p.y + px(y));
  return r;
}

void weatherDrawCb(lv_event_t* e) {
  lv_obj_t* o = lv_event_get_target_obj(e);
  for (const IconAnim& a : s_icons) {
    if (a.obj != o || !a.run) continue;
    const lv_opa_t opa = lv_obj_get_style_opa_recursive(o, LV_PART_MAIN);    // a stale block is pale
    for (uint8_t i = 0; partUsed(a, i); ++i) {
      const IconPart p = partOf(a, i);
      const PartPos& q = a.pos[i];
      lv_draw_image_dsc_t d;
      lv_draw_image_dsc_init(&d);
      d.base.obj = o;
      d.src      = p.img;
      d.opa      = LV_OPA_MIX2(q.opa, opa);
      d.rotation = q.rot;
      d.pivot.x  = p.img->header.w / 2;
      d.pivot.y  = p.img->header.h / 2;
      lv_area_t at;
      lv_obj_get_coords(o, &at);
      at.x1 += q.x;
      at.y1 += q.y;
      at.x2 = at.x1 + p.img->header.w - 1;
      at.y2 = at.y1 + p.img->header.h - 1;
      lv_draw_image(lv_event_get_layer(e), &d, &at);
    }
    return;
  }
}

// Shows the parts at this moment, or the plain image again (run = false).
// Only what moved is drawn again: one area for all drops, one for the sun...
void applyWeather(IconAnim& a, bool run, uint32_t now) {
  if (a.run != run) {
    a.run = run;
    lv_obj_set_style_image_opa(a.obj, run ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
    lv_obj_invalidate(a.obj);
  }
  if (!run) return;
  lv_area_t box, area = {};
  lv_obj_get_coords(a.obj, &box);
  uint8_t   move = M_STILL;              // what the area holds
  auto flush = [&]() {
    if (move != M_STILL) lv_obj_invalidate_area(a.obj, &area);
    move = M_STILL;
  };
  for (uint8_t i = 0; partUsed(a, i); ++i) {
    const PartPos q = partAt(a, i, now), old = a.pos[i];
    if (q == old) continue;
    a.pos[i] = q;
    const IconPart p = partOf(a, i);
    const uint8_t  m = a.weather->parts[i].move;
    if (m != move) flush();
    const int32_t  e = (m == M_TURN || m == M_ROCK) ? 1 : 0;       // smooth edges of a turned image
    const lv_area_t c = {box.x1 + LV_MIN(q.x, old.x) - e, box.y1 + LV_MIN(q.y, old.y) - e,
                         box.x1 + LV_MAX(q.x, old.x) + p.img->header.w - 1 + e,
                         box.y1 + LV_MAX(q.y, old.y) + p.img->header.h - 1 + e};
    if (move == M_STILL) area = c;
    else area = {LV_MIN(area.x1, c.x1), LV_MIN(area.y1, c.y1), LV_MAX(area.x2, c.x2), LV_MAX(area.y2, c.y2)};
    move = m;
  }
  flush();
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
  const int32_t end = static_cast<int32_t>(lv_arc_get_angle_end(arc));
  // the scale runs through 0 degrees: count on from its start
  auto unwrap = [start](int32_t deg) { return deg < start ? deg + 360 : deg; };
  lv_arc_set_end_angle(arc, from);
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, arc);
  lv_anim_set_exec_cb(&a, arcCb);
  lv_anim_set_values(&a, unwrap(from), unwrap(end));
  lv_anim_set_duration(&a, GLIDE_MS);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
  lv_anim_start(&a);
}

void arcGlideStop(lv_obj_t* arc) {
  if (!lv_anim_delete(arc, arcCb)) return;
  const int32_t v = lv_arc_get_value(arc);         // sets the angle only when it changes
  lv_arc_set_value(arc, v == lv_arc_get_min_value(arc) ? v + 1 : v - 1);
  lv_arc_set_value(arc, v);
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
void iconAnimate(lv_obj_t* obj, uint8_t kind, uint16_t image) {
  if (kind == TFT_LP_ANIM_NONE || kind >= TFT_LP_ANIM_COUNT) return;
  const Weather* weather = nullptr;
  if (kind == TFT_LP_ANIM_WEATHER) {
    for (const Weather& w : WEATHER) if (w.icon == image) weather = &w;
    if (!weather) return;                // nothing to show for an arrow, an umbrella...
  }
  uint8_t full = 0;
  for (const IconAnim& a : s_icons) full += a.obj && !a.weather;
  if (!weather && full >= FULL_ICONS) return;
  for (IconAnim& a : s_icons) {
    if (a.obj) continue;
    a.obj   = obj;
    a.kind  = kind;
    a.image = image != 0;
    a.last  = restValue(kind);
    a.weather = weather;
    lv_obj_add_event_cb(obj, iconDeletedCb, LV_EVENT_DELETE, nullptr);
    if (weather) {
      lv_obj_update_layout(obj);         // the size picks the parts
      lv_obj_add_event_cb(obj, weatherDrawCb, LV_EVENT_DRAW_MAIN, nullptr);
      applyWeather(a, animOn(), lv_tick_get());
      return;
    }
    if (animOn()) apply(a, valueAt(kind, lv_tick_get()));   // no flash at rest after a redraw
    return;
  }
}

void animTick50ms() {
  const bool     run = animOn() && !modalIsOpen() && !otaViewIsOpen();
  const uint32_t now = lv_tick_get();
  for (IconAnim& a : s_icons) {
    if (!a.obj) continue;
    if (a.weather) applyWeather(a, run, now);
    else apply(a, run ? valueAt(a.kind, now) : restValue(a.kind));
  }
}

}  // namespace tftui

#endif  // USE_TFT_DISPLAY
