// Generates examples/Z2S_Gateway/src/tft/tft_icons.h / .cpp from the Meteocons
// SVG set (Bas Milius, MIT licence, https://github.com/basmilius/meteocons).
//
//   npm install @resvg/resvg-js @meteocons/svg-static@0.1.0    (in any folder)
//   NODE_PATH=<that folder>/node_modules node extras/tft/tools/gen_icons.mjs
//
// Images are RGB565A8 (RGB565 plane, then an 8 bit alpha plane), drawn from
// flash without a decode buffer. The SVGs have wide margins: they are cropped
// to the middle CROP units of the 128 unit canvas.
import { createRequire } from 'node:module';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const require = createRequire(path.join(process.env.NODE_PATH, '..', 'x.js'));
const { Resvg } = require('@resvg/resvg-js');
const SVG = path.join(process.env.NODE_PATH, '@meteocons/svg-static/fill');
const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../../..');
const OUT = path.join(root, 'examples/Z2S_Gateway/src/tft');
const CROP = 104;
const SIZES = [24, 40, 64];

// enum suffix, svg, script names (first = documented)
const ICONS = [
  ['CLEAR_DAY', 'clear-day', ['clear', 'sun']],
  ['CLEAR_NIGHT', 'clear-night', ['clear-night', 'moon']],
  ['PARTLY_DAY', 'partly-cloudy-day', ['partly']],
  ['PARTLY_NIGHT', 'partly-cloudy-night', ['partly-night']],
  ['CLOUDY', 'overcast', ['cloudy']],
  ['FOG', 'fog', ['fog']],
  ['DRIZZLE', 'drizzle', ['drizzle']],
  ['RAIN', 'rain', ['rain']],
  ['SLEET', 'sleet', ['sleet']],
  ['SNOW', 'snow', ['snow']],
  ['SHOWERS_DAY', 'partly-cloudy-day-rain', ['showers']],
  ['SHOWERS_NIGHT', 'partly-cloudy-night-rain', ['showers-night']],
  ['SNOW_SHOWERS_DAY', 'partly-cloudy-day-snow', ['snow-showers']],
  ['SNOW_SHOWERS_NIGHT', 'partly-cloudy-night-snow', ['snow-showers-night']],
  ['THUNDER', 'thunderstorms-rain', ['thunder']],
  ['HAIL', 'hail', ['hail']],
  ['WIND', 'wind', ['wind']],
  ['SUNRISE', 'sunrise', ['sunrise']],
  ['SUNSET', 'sunset', ['sunset']],
  ['HUMIDITY', 'humidity', ['humidity']],
  ['THERMOMETER', 'thermometer', ['thermometer']],
  ['UMBRELLA', 'umbrella', ['umbrella']],
];
const ARROWS = ['N', 'NE', 'E', 'SE', 'S', 'SW', 'W', 'NW'];
const arrowSvg = deg => `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 128 128">
<path transform="rotate(${deg} 64 64)" d="M64 20 L98 104 L64 84 L30 104 Z" fill="#E6EDF3"/></svg>`;
// one-colour symbols from the fonts, tinted with the block's colour
const SYMBOLS = [
  ['bolt', 'TFT_SYMBOL_BOLT'], ['bulb', 'TFT_SYMBOL_BULB'], ['fire', 'TFT_SYMBOL_FIRE'],
  ['water', 'TFT_SYMBOL_WATER'], ['plug', 'TFT_SYMBOL_PLUG'], ['clock', 'TFT_SYMBOL_CLOCK'],
  ['walk', 'TFT_SYMBOL_WALK'], ['door-open', 'TFT_SYMBOL_DOOR_OPEN'],
  ['door-closed', 'TFT_SYMBOL_DOOR_CLOSED'], ['chip', 'TFT_SYMBOL_CHIP'],
  ['home', 'LV_SYMBOL_HOME'], ['bell', 'LV_SYMBOL_BELL'], ['warning', 'LV_SYMBOL_WARNING'],
  ['ok', 'LV_SYMBOL_OK'], ['close', 'LV_SYMBOL_CLOSE'], ['wifi', 'LV_SYMBOL_WIFI'],
  ['battery', 'LV_SYMBOL_BATTERY_FULL'], ['up', 'LV_SYMBOL_UP'], ['down', 'LV_SYMBOL_DOWN'],
  ['refresh', 'LV_SYMBOL_REFRESH'], ['envelope', 'LV_SYMBOL_ENVELOPE'], ['trash', 'LV_SYMBOL_TRASH'],
  ['list', 'LV_SYMBOL_LIST'], ['power', 'LV_SYMBOL_POWER'], ['charge', 'LV_SYMBOL_CHARGE'],
];

function render(svg, size) {
  const m = (128 - CROP) / 2;
  if (!/viewBox="0 0 128 128"/.test(svg)) throw new Error('unexpected viewBox');
  svg = svg.replace('viewBox="0 0 128 128"', `viewBox="${m} ${m} ${CROP} ${CROP}"`)
           .replace(/(<svg[^>]*?) width="[^"]*"/, '$1').replace(/(<svg[^>]*?) height="[^"]*"/, '$1');
  const r = new Resvg(svg, { fitTo: { mode: 'width', value: size } }).render();
  if (r.width !== size || r.height !== size) throw new Error('size');
  const px = r.pixels, n = size * size, out = Buffer.alloc(n * 3);
  for (let i = 0; i < n; i++) {
    const a = px[i * 4 + 3];                       // premultiplied -> straight
    const c = k => (a ? Math.min(255, Math.round(px[i * 4 + k] * 255 / a)) : 0);
    const v = (Math.round(c(0) * 31 / 255) << 11) | (Math.round(c(1) * 63 / 255) << 5) |
              Math.round(c(2) * 31 / 255);
    out.writeUInt16LE(v, i * 2);
    out[n * 2 + i] = a;
  }
  return out;
}

const imgs = [], table = [];
let bytes = 0;
function add(name, svg, sizes) {
  const row = [];
  for (const s of SIZES) {
    if (!sizes.includes(s)) { row.push('nullptr'); continue; }
    let d = render(svg, s);
    bytes += d.length;
    if (d.length % 4) d = Buffer.concat([d, Buffer.alloc(4 - d.length % 4)]);
    const id = `ic_${name.toLowerCase()}_${s}`;
    const w = [];
    for (let i = 0; i < d.length; i += 4) {
      const v = d.readUInt32LE(i);
      w.push(v < 10 ? String(v) : '0x' + v.toString(16));
    }
    const lines = [];
    for (let i = 0; i < w.length; i += 12) lines.push('  ' + w.slice(i, i + 12).join(',') + ',');
    imgs.push(`static const uint32_t ${id}_px[] = {\n${lines.join('\n')}\n};\n` +
              `static const lv_image_dsc_t ${id} = ICON_DSC(${s}, ${id}_px);\n`);
    row.push('&' + id);
  }
  table.push(`  {${row.join(', ')}},   // ${name}`);
}
for (const [n, f] of ICONS) add(n, fs.readFileSync(path.join(SVG, f + '.svg'), 'utf8'), SIZES);
ARROWS.forEach((a, i) => add('ARROW_' + a, arrowSvg(i * 45), [24, 40]));

const all = [...ICONS.map(i => i[0]), ...ARROWS.map(a => 'ARROW_' + a)];
const names = [];
for (const [n, , nn] of ICONS) for (const k of nn) names.push([k, 'TFT_ICON_' + n]);
SYMBOLS.forEach(([k], i) => names.push([k, `TFT_ICON_SYMBOL_BASE + ${i}`]));
const HEAD = '// Generated by extras/tft/tools/gen_icons.mjs - do not edit by hand.\n' +
  '// Weather images: Meteocons, Copyright (c) 2020-present Bas Milius, MIT licence\n' +
  '// (https://github.com/basmilius/meteocons).\n';

fs.writeFileSync(path.join(OUT, 'tft_icons.h'), `#pragma once

${HEAD}
#include <stdint.h>
#include "tft_config.h"

#if defined(USE_TFT_DISPLAY)

enum TftIconId : uint16_t {
  TFT_ICON_NONE = 0,
${all.map(n => `  TFT_ICON_${n},`).join('\n')}
  TFT_ICON_IMAGE_END,
  TFT_ICON_SYMBOL_BASE = 100       // font symbols, tinted
};

struct TftIconName { const char* name; uint16_t id; };

static constexpr uint16_t TFT_ICON_NAME_COUNT   = ${names.length};
static constexpr uint16_t TFT_ICON_SYMBOL_COUNT = ${SYMBOLS.length};
extern const TftIconName TFT_ICON_NAMES[TFT_ICON_NAME_COUNT];

#endif  // USE_TFT_DISPLAY
`);
fs.writeFileSync(path.join(OUT, 'tft_icons.cpp'), `${HEAD}
#include "tft_icons.h"

#if defined(USE_TFT_DISPLAY)

#include "tft_ui_internal.h"

// ${bytes} B of pixels
#define ICON_DSC(s, px) { \\
  .header = { .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565A8, .flags = 0, \\
              .w = (s), .h = (s), .stride = (s) * 2, .reserved_2 = 0 }, \\
  .data_size = (s) * (s) * 3, .data = reinterpret_cast<const uint8_t*>(px), \\
  .reserved = nullptr, .reserved_2 = nullptr }

${imgs.join('\n')}
static const lv_image_dsc_t* const IMAGES[][3] = {   // ${SIZES.join(', ')} px
${table.join('\n')}
};
static_assert(sizeof(IMAGES) / sizeof(IMAGES[0]) == TFT_ICON_IMAGE_END - 1, "icon table");

static const char* const SYMBOLS[TFT_ICON_SYMBOL_COUNT] = {
${SYMBOLS.map(s => '  ' + s[1] + ',').join('\n')}
};

const TftIconName TFT_ICON_NAMES[TFT_ICON_NAME_COUNT] = {
${names.map(([k, v]) => `  {"${k}", ${v}},`).join('\n')}
};

namespace tftui {

const lv_image_dsc_t* iconImage(uint16_t id, int32_t size) {
  if (id == 0 || id >= TFT_ICON_IMAGE_END) return nullptr;
  const lv_image_dsc_t* const* r = IMAGES[id - 1];
  if (size >= 64 && r[2]) return r[2];
  if (size >= 40 && r[1]) return r[1];
  return r[0];
}

const char* iconSymbol(uint16_t id) {
  if (id < TFT_ICON_SYMBOL_BASE || id >= TFT_ICON_SYMBOL_BASE + TFT_ICON_SYMBOL_COUNT) return nullptr;
  return SYMBOLS[id - TFT_ICON_SYMBOL_BASE];
}

}  // namespace tftui

#endif  // USE_TFT_DISPLAY
`);
console.log(`${all.length} icons, ${bytes} B`);
