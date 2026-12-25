// Generates examples/Z2S_Gateway/src/tft/tft_icons.h / .cpp from the Meteocons
// SVG set (Bas Milius, MIT licence, https://github.com/basmilius/meteocons).
//
//   npm install @resvg/resvg-js @meteocons/svg-static@0.1.0    (in any folder)
//   NODE_PATH=<that folder>/node_modules node extras/tft/tools/gen_icons.mjs
//
// Images are RGB565A8 (RGB565 plane, then an 8 bit alpha plane), drawn from
// flash without a decode buffer. The SVGs have wide margins: they are cropped
// to the middle CROP units of the 128 unit canvas.
//
// The moving parts for anim = "weather" are single elements of the same SVGs,
// cropped to what they cover, with their place in the icon. The animation puts
// them together (tft_ui_anim.cpp).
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
  // the icons of gen_fonts.py
  ...JSON.parse(fs.readFileSync(new URL('tft_symbols.json', import.meta.url))).map(([n, c]) => [n, `"${c}"`]),
];

// Moving parts: enum suffix, svg, element. A part with a centre turns around it.
const SKY_CENTRE = [39, 51];                       // the small sun and moon behind the cloud
const PARTS = [
  ['CLOUD', 'rain', path_('Cloud_2')],
  ['CLOUD_BACK', 'overcast', path_('Cloud')],
  ['SUN', 'partly-cloudy-day', /<g id="Sun">[\s\S]*?<\/g>\s*<\/g>/, SKY_CENTRE],
  ['MOON', 'partly-cloudy-night', path_('Moon_2'), SKY_CENTRE],
  ['DROP', 'rain', path_('Raindrop 2')],
  ['DROP_SHORT', 'drizzle', path_('Raindrop 2')],
  ['FLAKE', 'snow', path_('Snowflake 2')],
  ['HAIL', 'hail', path_('Ice Ball 2')],
  ['BOLT', 'thunderstorms-rain', path_('Lightning Bolt')],
  ['FOG_LINE', 'fog', path_('Line 2')],
  ['WIND_UPPER', 'wind', path_('Wind Line 1')],
  ['WIND_LOWER', 'wind', path_('Wind Line 1_2')],
];
function path_(id) { return new RegExp(`<path id="${id}" [^>]*/>`); }

function render(svg, size) {
  const m = (128 - CROP) / 2;
  if (!/viewBox="0 0 128 128"/.test(svg)) throw new Error('unexpected viewBox');
  svg = svg.replace('viewBox="0 0 128 128"', `viewBox="${m} ${m} ${CROP} ${CROP}"`)
           .replace(/(<svg[^>]*?) width="[^"]*"/, '$1').replace(/(<svg[^>]*?) height="[^"]*"/, '$1');
  const r = new Resvg(svg, { fitTo: { mode: 'width', value: size } }).render();
  if (r.width !== size || r.height !== size) throw new Error('size');
  return pack(r.pixels, size * size);
}

function pack(px, n) {
  const out = Buffer.alloc(n * 3);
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

// One element: {x, y, w, h, d}, its box in the icon of this size
function renderPart(file, re, size, centre) {
  const src = fs.readFileSync(path.join(SVG, file + '.svg'), 'utf8');
  const el = src.match(re), defs = src.match(/<defs>[\s\S]*<\/defs>/);
  if (!el) throw new Error(`${file}: ${re} not found`);
  const m = (128 - CROP) / 2, k = size / CROP;
  // a centre lands between pixels: an even box turns without wobbling
  const mid = centre && centre.map(c => Math.round((c - m) * k));
  const shift = centre ? centre.map((c, i) => mid[i] / k + m - c) : [0, 0];
  const svg = `<svg xmlns="http://www.w3.org/2000/svg" fill="none" viewBox="${m} ${m} ${CROP} ${CROP}">` +
              `<g transform="translate(${shift})">${el[0]}</g>${defs ? defs[0] : ''}</svg>`;
  const px = new Resvg(svg, { fitTo: { mode: 'width', value: size } }).render().pixels;
  let x1 = size, y1 = size, x2 = -1, y2 = -1;
  for (let y = 0; y < size; y++) for (let x = 0; x < size; x++) {
    if (px[(y * size + x) * 4 + 3] < 8) continue;
    x1 = Math.min(x1, x); x2 = Math.max(x2, x); y1 = Math.min(y1, y); y2 = Math.max(y2, y);
  }
  if (x2 < 0) throw new Error(`${file}: ${re} is empty`);
  if (mid) {
    const r = Math.max(mid[0] - x1, mid[1] - y1, x2 + 1 - mid[0], y2 + 1 - mid[1]);
    x1 = mid[0] - r; y1 = mid[1] - r; x2 = mid[0] + r - 1; y2 = mid[1] + r - 1;
    if (x1 < 0 || y1 < 0 || x2 >= size || y2 >= size) throw new Error(`${file}: ${re} leaves the icon`);
  }
  const w = x2 - x1 + 1, h = y2 - y1 + 1, out = Buffer.alloc(w * h * 4);
  for (let y = 0; y < h; y++) px.copy(out, y * w * 4, ((y1 + y) * size + x1) * 4, ((y1 + y) * size + x1 + w) * 4);
  return { x: x1, y: y1, w, h, d: pack(out, w * h) };
}

const imgs = [], table = [], parts = [];
let bytes = 0, partBytes = 0;
function emit(id, d, dsc) {
  if (d.length % 4) d = Buffer.concat([d, Buffer.alloc(4 - d.length % 4)]);
  const w = [];
  for (let i = 0; i < d.length; i += 4) {
    const v = d.readUInt32LE(i);
    w.push(v < 10 ? String(v) : '0x' + v.toString(16));
  }
  const lines = [];
  for (let i = 0; i < w.length; i += 12) lines.push('  ' + w.slice(i, i + 12).join(',') + ',');
  imgs.push(`static const uint32_t ${id}_px[] = {\n${lines.join('\n')}\n};\n` +
            `static const lv_image_dsc_t ${id} = ${dsc}, ${id}_px);\n`);
}
function add(name, svg, sizes) {
  const row = [];
  for (const s of SIZES) {
    if (!sizes.includes(s)) { row.push('nullptr'); continue; }
    const d = render(svg, s);
    bytes += d.length;
    const id = `ic_${name.toLowerCase()}_${s}`;
    emit(id, d, `ICON_DSC(${s}`);
    row.push('&' + id);
  }
  table.push(`  {${row.join(', ')}},   // ${name}`);
}
for (const [n, f] of ICONS) add(n, fs.readFileSync(path.join(SVG, f + '.svg'), 'utf8'), SIZES);
ARROWS.forEach((a, i) => add('ARROW_' + a, arrowSvg(i * 45), [24, 40]));
for (const [n, f, re, centre] of PARTS) {
  const row = SIZES.map(s => {
    const p = renderPart(f, re, s, centre), id = `pt_${n.toLowerCase()}_${s}`;
    partBytes += p.d.length;
    emit(id, p.d, `IMAGE_DSC(${p.w}, ${p.h}`);
    return `{&${id}, ${p.x}, ${p.y}}`;
  });
  parts.push(`  {${row.join(', ')}},   // ${n}`);
}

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

// Moving parts of the weather images (anim = "weather")
enum TftIconPartId : uint8_t {
  TFT_PART_NONE = 0,
${PARTS.map(p => `  TFT_PART_${p[0]},`).join('\n')}
  TFT_PART_END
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

// ${bytes} B of pixels, ${partBytes} B more for the moving parts
#define IMAGE_DSC(iw, ih, px) { \\
  .header = { .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565A8, .flags = 0, \\
              .w = (iw), .h = (ih), .stride = (iw) * 2, .reserved_2 = 0 }, \\
  .data_size = (iw) * (ih) * 3, .data = reinterpret_cast<const uint8_t*>(px), \\
  .reserved = nullptr, .reserved_2 = nullptr }
#define ICON_DSC(s, px) IMAGE_DSC(s, s, px)

${imgs.join('\n')}
static const lv_image_dsc_t* const IMAGES[][3] = {   // ${SIZES.join(', ')} px
${table.join('\n')}
};
static_assert(sizeof(IMAGES) / sizeof(IMAGES[0]) == TFT_ICON_IMAGE_END - 1, "icon table");

static const tftui::IconPart PARTS[TFT_PART_END - 1][3] = {
${parts.join('\n')}
};

static const char* const SYMBOLS[TFT_ICON_SYMBOL_COUNT] = {
${SYMBOLS.map(s => '  ' + s[1] + ',').join('\n')}
};

const TftIconName TFT_ICON_NAMES[TFT_ICON_NAME_COUNT] = {
${names.map(([k, v]) => `  {"${k}", ${v}},`).join('\n')}
};

namespace tftui {

const IconPart& iconPart(uint8_t part, int32_t size) {
  return PARTS[part - 1][(size >= 64) ? 2 : (size >= 40) ? 1 : 0];
}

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
console.log(`${all.length} icons, ${bytes} B, ${PARTS.length} moving parts, ${partBytes} B`);
