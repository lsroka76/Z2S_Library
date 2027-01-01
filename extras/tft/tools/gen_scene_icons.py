#!/usr/bin/env python3
"""Scene icons for the web editor: writes the "const SI=..." line of
extras/tft/web/tft_editor.html (name, width of the box, SVG path). The order is
TftScene::icon 1..30, the same as SCENE_ICONS in tft_ui_scenes.cpp; add new ones
at the end only. Run gen_web_assets.py afterwards.

Needs fontTools and the FontAwesome font of LVGL:
  python3 extras/tft/tools/gen_scene_icons.py \\
      /path/to/lvgl/scripts/built_in_font/FontAwesome5-Solid+Brands+Regular.woff
"""
import json
import pathlib
import re
import sys

from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
from fontTools.ttLib import TTFont

ICONS = [  # code point; E1xx = Material Design Icons, mdi_icons.json
    ("star", 0xF005), ("film", 0xF008), ("tv", 0xF26C), ("music", 0xF001), ("food", 0xF2E7),
    ("coffee", 0xF0F4), ("moon", 0xF186), ("bed", 0xF236), ("sun", 0xF185), ("home", 0xF015),
    ("walk", 0xF554), ("car", 0xF1B9), ("door", 0xF52A), ("lock", 0xF023), ("bulb", 0xF0EB),
    ("lamp", 0xE10A), ("power", 0xF011), ("broom", 0xF51A), ("bath", 0xF2CD), ("couch", 0xF4B8),
    ("people", 0xF0C0), ("book", 0xF02D), ("heart", 0xF004), ("fire", 0xF06D), ("cold", 0xF2DC),
    ("blind", 0xE104), ("blind-open", 0xE105), ("plane", 0xF072), ("gift", 0xF06B), ("bell", 0xF0F3),
]

tools = pathlib.Path(__file__).resolve().parent
html = tools.parent / "web/tft_editor.html"
mdi = {int(e[1], 16): e[3] for e in json.loads((tools / "mdi_icons.json").read_text())}
font = TTFont(sys.argv[1])
cmap, glyphs = font.getBestCmap(), font.getGlyphSet()

out = []
for name, cp in ICONS:
    if cp in mdi:
        out.append([name, 24, mdi[cp]])
        continue
    glyph = glyphs[cmap[cp]]
    k = 512 / font["head"].unitsPerEm
    pen = SVGPathPen(glyphs, ntos=lambda v: str(round(v)))
    glyph.draw(TransformPen(pen, (k, 0, 0, -k, 0, 448)))
    out.append([name, round(glyph.width * k), pen.getCommands()])

text = html.read_text()
line = "const SI=" + json.dumps(out, separators=(",", ":")) + ";"
text, n = re.subn(r"^const SI=.*;$", lambda _: line, text, flags=re.M)
if n != 1:
    sys.exit("no single 'const SI=' line in " + str(html))
html.write_text(text, newline="\n")
print(f"{len(out)} icons, {len(line)} bytes")
