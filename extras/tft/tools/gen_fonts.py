#!/usr/bin/env python3
"""Generates the fonts of the TFT that LVGL does not ship:

  tft_font_12.cpp        Montserrat 12 px, the same characters as 14..28
  tft_font_sym_N.cpp     arrows, stars, maths, euro... and more Font Awesome icons;
                         the fallback of every other font of that size
  tft_font_mono_N.cpp    DejaVu Sans Mono (font_family = "mono")
  ../../../docs/user-guide/lua-tft-characters.md   the table of characters
  ../../../docs/assets/tft-symbols.png             its picture of the icons

  npm install lv_font_conv@1.5.3                   (in any folder)
  git clone -b v9.3.0 --depth 1 https://github.com/lvgl/lvgl.git
  DejaVuSansMono.ttf 2.37 from https://dejavu-fonts.github.io or fonts-dejavu-mono

  pip install fonttools pillow

  python3 extras/tft/tools/gen_fonts.py <folder>/node_modules/.bin/lv_font_conv <lvgl> <DejaVuSansMono.ttf>

mdi_icons.json: icons Font Awesome 5 Free does not have, from Material Design
Icons 7.4.47 (https://github.com/Templarian/MaterialDesign, Apache License 2.0):
our name, our code (private use area), the name there, the outline.

The names of the icons (ICONS, MDI) also go into gen_icons.mjs: run that one too after
a change (it reads tft_symbols.json, written here).
"""
import json
import pathlib
import re
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[3]
OUT = ROOT / "examples/Z2S_Gateway/src/tft"
SIZES = (12, 14, 16, 22, 28)

# (heading, characters); Montserrat where it has them, else DejaVu Sans
TEXT = [
    ("Arrows", "←↑→↓↔↕↖↗↘↙↺↻⇐⇒"),
    ("Stars, hearts, shapes", "★☆♥♡♦◆◇●○◐■□▪▲▼◀▶△▽"),
    ("Marks and signs", "✓✔✗☐☑☒☀☁☂☾❄⚡⚠♨♻☎☺☹♪♫"),
    ("Mathematics", "≤≥≠≈≡∞√∑∆∂∫∅∠"),
    ("Greek", "Ωαβγδθλμπσφω"),
    ("Superscripts and subscripts", "⁰⁴⁵⁶⁷⁸⁹⁺⁻ⁿ₀₁₂₃₄₅₆₇₈₉"),
    ("Units and currency", "€‰№™℃℉"),
]
# in the fonts since the start (Latin-1), listed for the table only
LATIN1 = ("In every version", "°±×÷µ¹²³¼½¾£§©®·«»¿¡•–")

ICONS = [
    ("star", 0xF005), ("heart", 0xF004), ("calendar", 0xF073), ("calendar-check", 0xF274),
    ("hourglass", 0xF254), ("stopwatch", 0xF2F2), ("lock", 0xF023), ("unlock", 0xF09C),
    ("key", 0xF084), ("shield", 0xF3ED), ("user", 0xF007), ("users", 0xF0C0), ("baby", 0xF77C),
    ("paw", 0xF1B0), ("bed", 0xF236), ("couch", 0xF4B8), ("bath", 0xF2CD), ("shower", 0xF2CC),
    ("toilet", 0xF7D8), ("utensils", 0xF2E7), ("coffee", 0xF0F4), ("tv", 0xF26C),
    ("desktop", 0xF108), ("server", 0xF233), ("phone", 0xF095), ("mobile", 0xF10B),
    ("camera", 0xF030), ("microphone", 0xF130), ("hot", 0xF769), ("cold", 0xF76B),
    ("drop", 0xF043), ("leaf", 0xF06C), ("tree", 0xF1BB), ("seedling", 0xF4D8),
    ("solar-panel", 0xF5BA), ("charging-station", 0xF5E7), ("gas", 0xF52F), ("factory", 0xF275),
    ("car", 0xF1B9), ("bus", 0xF207), ("train", 0xF238), ("plane", 0xF072), ("bicycle", 0xF206),
    ("garage", 0xF494), ("cart", 0xF07A), ("gift", 0xF06B), ("cake", 0xF1FD), ("church", 0xF51D),
    ("school", 0xF19D), ("recycle", 0xF1B8), ("dumpster", 0xF793), ("radiation", 0xF7B9),
    ("smoking", 0xF48D), ("chart", 0xF201), ("bars", 0xF080), ("coins", 0xF51E),
    ("wallet", 0xF555), ("info", 0xF05A), ("question", 0xF059), ("alert", 0xF06A),
    ("check", 0xF058), ("cross", 0xF057), ("flag", 0xF024), ("pin", 0xF3C5), ("globe", 0xF0AC),
    ("robot", 0xF544), ("toggle-on", 0xF205), ("toggle-off", 0xF204), ("moon-symbol", 0xF186),
    ("sun-symbol", 0xF185), ("cloud-symbol", 0xF0C2), ("pills", 0xF484), ("broom", 0xF51A),
    ("tools", 0xF7D9), ("wrench", 0xF0AD), ("gauge", 0xF3FD), ("sliders", 0xF1DE),
    ("newspaper", 0xF1EA), ("book", 0xF02D), ("comment", 0xF075), ("thumbs-up", 0xF164),
    ("thumbs-down", 0xF165), ("smile", 0xF118), ("frown", 0xF119), ("hot-tub", 0xF593),
    ("snowplow", 0xF7D2),
]
MDI = json.loads((pathlib.Path(__file__).parent / "mdi_icons.json").read_text(encoding="utf-8"))
MDI_ICONS = [(n, int(c, 16)) for n, c, _, _ in MDI]      # since 1.9.62
# names since the first Lua pages; their glyphs are in the fonts themselves
OLD_ICONS = [
    ("bolt", 0xF0E7), ("bulb", 0xF0EB), ("fire", 0xF06D), ("water", 0xF773), ("plug", 0xF1E6),
    ("clock", 0xF017), ("walk", 0xF554), ("door-open", 0xF52B), ("door-closed", 0xF52A),
    ("chip", 0xF2DB), ("home", 0xF015), ("bell", 0xF0F3), ("warning", 0xF071), ("ok", 0xF00C),
    ("close", 0xF00D), ("wifi", 0xF1EB), ("battery", 0xF240), ("up", 0xF077), ("down", 0xF078),
    ("refresh", 0xF021), ("envelope", 0xF0E0), ("trash", 0xF2ED), ("list", 0xF00B),
    ("power", 0xF011), ("charge", 0xF0E7),
]


def cmap(path):
    from fontTools.ttLib import TTFont  # pip install fonttools
    return TTFont(path).getBestCmap()


def mdi_font(path):
    """The outlines of mdi_icons.json as a font: 20 of their 24 units are one em"""
    from fontTools.fontBuilder import FontBuilder
    from fontTools.misc.transform import Transform
    from fontTools.pens.cu2quPen import Cu2QuPen
    from fontTools.pens.transformPen import TransformPen
    from fontTools.pens.ttGlyphPen import TTGlyphPen
    from fontTools.svgLib.path import parse_path
    k = 1000 / 20
    glyphs = {".notdef": TTGlyphPen(None).glyph()}
    for name, _, _, d in MDI:
        pen = TTGlyphPen(None)
        # as the Font Awesome glyphs: centred a bit above the baseline
        parse_path(d, TransformPen(Cu2QuPen(pen, 1.0), Transform(k, 0, 0, -k, -2 * k, 875 + 2 * k)))
        glyphs[name] = pen.glyph()
    fb = FontBuilder(1000, isTTF=True)
    fb.setupGlyphOrder(list(glyphs))
    fb.setupCharacterMap({c: n for n, c in MDI_ICONS})
    fb.setupGlyf(glyphs)
    fb.setupHorizontalMetrics({n: (1000, fb.font["glyf"][n].xMin if n != ".notdef" else 0) for n in glyphs})
    fb.setupHorizontalHeader(ascent=875, descent=-125)
    fb.setupNameTable({"familyName": "Z2S TFT icons", "styleName": "Regular"})
    fb.setupOS2(sTypoAscender=875, sTypoDescender=-125)
    fb.setupPost()
    fb.save(path)


def main():
    tmp = tempfile.TemporaryDirectory()
    mdi = pathlib.Path(tmp.name) / "mdi.ttf"
    mdi_font(mdi)
    conv, lvgl, mono = sys.argv[1], pathlib.Path(sys.argv[2]), sys.argv[3]
    src = lvgl / "scripts/built_in_font"
    mont, dejavu = src / "Montserrat-Medium.ttf", src / "DejaVuSans.ttf"
    fa = src / "FontAwesome5-Solid+Brands+Regular.woff"
    have = {p: cmap(p) for p in (mont, dejavu, fa, mono)}

    chars = [ord(c) for _, s in TEXT for c in s]
    from_mont = [c for c in chars if c in have[mont]]
    from_dejavu = [c for c in chars if c not in have[mont]]
    for c in from_dejavu:
        assert c in have[dejavu], hex(c)
    for name, c in ICONS:
        assert c in have[fa], name
    lst = lambda v: ",".join(hex(c) for c in sorted(set(v)))

    def generate(name, size, fonts, metrics, fallback, note, extra=()):
        args = [conv, "--no-compress", "--no-prefilter", "--bpp", "4", "--size", str(size)]
        for path, r in fonts:
            args += ["--font", str(path), "-r", r]
        with tempfile.TemporaryDirectory() as tmp:
            out = pathlib.Path(tmp) / f"{name}.c"
            subprocess.run(args + ["--format", "lvgl", "-o", str(out), "--force-fast-kern-format",
                                   "--lv-font-name", name, *extra], check=True)
            s = out.read_text(encoding="utf-8")
        s = re.sub(r"/\*{70,}.*?\*{70,}/\n", "", s, count=1, flags=re.S)
        s = re.sub(r"#ifdef LV_LVGL_H_INCLUDE_SIMPLE.*?#endif\n", "", s, count=1, flags=re.S)
        s = re.sub(r"\n +/\* U\+[0-9A-F]+ .*?\*/", "", s)
        if metrics:                      # rows of the same height whatever the font
            s = re.sub(r"\.line_height = \d+", f".line_height = {metrics[0]}", s)
            s = re.sub(r"\.base_line = -?\d+", f".base_line = {metrics[1]}", s)
        if fallback:
            assert ".fallback = NULL" in s
            s = s.replace(".fallback = NULL", f".fallback = &{fallback}")
        head = (f"// Generated by extras/tft/tools/gen_fonts.py (lv_font_conv 1.5.3), {size} px, 4 bpp.\n"
                f"// {note}\n// Compiled only in the TFT build (USE_TFT_DISPLAY).\n"
                '#include "tft_config.h"\n\n#if defined(USE_TFT_DISPLAY)\n\n#include "tft_fonts.h"\n')
        path = OUT / (name.replace("z2s_", "tft_") + ".cpp")
        path.write_text(head + s.rstrip() + "\n\n#endif  // USE_TFT_DISPLAY\n", encoding="utf-8")

    def metrics(size):
        s = (OUT / f"tft_font_{size}.cpp").read_text(encoding="utf-8")
        return tuple(int(re.search(k + r" = (\d+)", s).group(1)) for k in (r"\.line_height", r"\.base_line"))

    # the ranges of the 14 px font
    old = (OUT / "tft_font_14.cpp").read_text(encoding="utf-8")
    base = re.search(r"Montserrat-Medium.ttf -r (\S+) --font \S+ -r (\S+)", old)
    generate("z2s_font_12", 12, [(mont, base.group(1)), (fa, base.group(2))], None, "z2s_font_sym_12",
             "Montserrat Medium and Font Awesome 5 Free (both OFL), as in tft_font_14.cpp")
    for size in SIZES:
        generate(f"z2s_font_sym_{size}", size,
                 [(mont, lst(from_mont)), (dejavu, lst(from_dejavu)), (fa, lst(c for _, c in ICONS)),
                  (mdi, lst(c for _, c in MDI_ICONS))],
                 metrics(size), None,
                 "Montserrat Medium and Font Awesome 5 Free (both OFL), DejaVu Sans (free licence),\n"
                 "// Material Design Icons (Apache License 2.0)")
        generate(f"z2s_font_mono_{size}", size,
                 [(mono, "0x20-0x7E,0xA0-0x17F,0x2013,0x2022," + lst(c for c in chars if c in have[mono]))],
                 metrics(size), f"z2s_font_{size}", "DejaVu Sans Mono 2.37 (free licence)",
                 ["--no-kerning"])

    (pathlib.Path(__file__).parent / "tft_symbols.json").write_text(
        json.dumps([[n, "\\u%04X" % c] for n, c in ICONS + MDI_ICONS], indent=0) + "\n", encoding="utf-8")
    docs(ROOT / "docs/user-guide/lua-tft-characters.md")
    picture(ROOT / "docs/assets/tft-symbols.png", fa, mdi, mont)


def docs(path):
    t = ["# Characters and symbols on the TFT", "",
         "<!-- Generated by extras/tft/tools/gen_fonts.py - do not edit by hand. -->", "",
         "Everything the fonts of the TFT display can show in the texts of a [Lua page](lua-api.md#pages-on-the-tft-display), "
         "in every size from 12 to 28. The 48 px font, used for large values, has only `0-9 : . , - + % ° C F` and the space.", "",
         "Letters: the whole Latin alphabet with the accents of Polish and the other languages of Central and Western Europe "
         "(U+0020–U+007E, U+00A0–U+017F).", "",
         "## Characters", "",
         "Copy them straight into the script, or write the code: `\"25 m\\u{00B3}\"` is the same as `\"25 m³\"`.", "",
         "All but the first row need version 1.9.58.", ""]
    for name, s in [LATIN1] + TEXT:
        t += [f"### {name}", "", "| Character | In Lua | Character | In Lua | Character | In Lua | Character | In Lua |",
              "| :-: | --- | :-: | --- | :-: | --- | :-: | --- |"]
        cells = [f"{c} | `\\u{{{ord(c):04X}}}`" for c in s]
        for i in range(0, len(cells), 4):
            row = cells[i:i + 4]
            t.append("| " + " | ".join(row + [" | "] * (4 - len(row))) + " |")
        t.append("")
    t += ["Typographic quotes and long dashes become `\"`, `'` and `–`, other characters without a glyph show as a box.", "",
          "## Symbols", "",
          "One-colour symbols. As an icon use the name: `icon = \"calendar\"`. Inside any text use the code: "
          "`\"\\u{F073} 24.12\"`.", "",
          "![Symbols with their names](../assets/tft-symbols.png)", "",
          "| Name | In Lua | Name | In Lua | Name | In Lua |", "| --- | --- | --- | --- | --- | --- |"]
    cells = [f"`{n}` | `\\u{{{c:04X}}}`" for n, c in OLD_ICONS + ICONS + MDI_ICONS]
    for i in range(0, len(cells), 3):
        row = cells[i:i + 3]
        t.append("| " + " | ".join(row + [" | "] * (3 - len(row))) + " |")
    n = len(OLD_ICONS)
    t += ["", f"The first {n} names (up to `{OLD_ICONS[-1][0]}`) work in every version with Lua pages, the last {len(MDI_ICONS)} (from `{MDI_ICONS[0][0]}`) need 1.9.62, the others 1.9.58. "
          "The coloured weather icons are listed in the [Lua API](lua-api.md#blocks).", ""]
    path.write_text("\n".join(t), encoding="utf-8")


def picture(path, fa, mdi, mont):
    from PIL import Image, ImageDraw, ImageFont  # pip install pillow
    names, cols, w, h = OLD_ICONS + ICONS + MDI_ICONS, 8, 150, 76
    img = Image.new("RGB", (cols * w, (len(names) + cols - 1) // cols * h), "#0B0F14")
    d = ImageDraw.Draw(img)
    big, own = ImageFont.truetype(str(fa), 28), ImageFont.truetype(str(mdi), 28)
    small = ImageFont.truetype(str(mont), 14)
    for i, (name, c) in enumerate(names):
        x, y = i % cols * w, i // cols * h
        d.rounded_rectangle((x + 3, y + 3, x + w - 4, y + h - 4), 8, fill="#161D26", outline="#283342")
        d.text((x + w // 2, y + 28), chr(c), font=own if c < 0xF000 else big, fill="#E6EDF3", anchor="mm")
        d.text((x + w // 2, y + 58), name, font=small, fill="#8B98A9", anchor="mm")
    path.parent.mkdir(exist_ok=True)
    img.save(path)


if __name__ == "__main__":
    main()
