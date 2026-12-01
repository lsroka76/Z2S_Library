#!/usr/bin/env python3
"""Generate the supported-devices list from the Z2S device database.

Reads the entries between //DEVICES_START and //DEVICES_END in
src/z2s_devices_database.h and writes a Markdown page with one row per
manufacturer name / model ID pair.

Usage (from the repository root):
    python3 tools/gen_supported_devices.py                       # writes supported-devices.md
    python3 tools/gen_supported_devices.py docs/devices/supported-devices.md

Only the Python standard library is used, so it runs on any CI runner
or PC with Python 3.8+.
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DATABASE = ROOT / "src" / "z2s_devices_database.h"
VERSION_FILE = ROOT / "examples" / "Z2S_Gateway" / "z2s_version_info.h"
DEFAULT_OUTPUT = ROOT / "supported-devices.md"

DESC_PREFIX = "Z2S_DEVICE_DESC_"


def strip_comments(text: str) -> str:
    """Remove /* */ and // comments, keeping string literals intact."""
    out = []
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if c == '"':
            j = i + 1
            while j < n and text[j] != '"':
                j += 2 if text[j] == "\\" else 1
            out.append(text[i:j + 1])
            i = j + 1
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append("\n" * text.count("\n", i, j))
            i = j
        elif text.startswith("//", i):
            j = text.find("\n", i)
            i = n if j < 0 else j
        else:
            out.append(c)
            i += 1
    return "".join(out)


def top_level_entries(block: str):
    """Yield the text of each top-level { ... } entry."""
    depth, start, in_str = 0, None, False
    for i, c in enumerate(block):
        if in_str:
            if c == '"' and block[i - 1] != "\\":
                in_str = False
            continue
        if c == '"':
            in_str = True
        elif c == "{":
            if depth == 0:
                start = i
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0 and start is not None:
                yield block[start:i + 1]
                start = None


def field(entry: str, name: str) -> str:
    # C++ allows spaces after the dot (". z2s_device_desc_id = ..."), so match them too.
    m = re.search(r"\.\s*" + name + r'\s*=\s*"((?:[^"\\]|\\.)*)"', entry)
    if m:
        return m.group(1)
    m = re.search(r"\.\s*" + name + r"\s*=\s*([A-Za-z0-9_]+)", entry)
    return m.group(1) if m else ""


def read_version() -> str:
    m = re.search(r'#define\s+Z2S_VERSION\s+"([^"]+)"',
                  VERSION_FILE.read_text(encoding="utf-8", errors="replace"))
    return m.group(1) if m else "unknown"


def load_devices():
    text = DATABASE.read_text(encoding="utf-8", errors="replace")
    start = text.find("//DEVICES_START")
    end = text.find("//DEVICES_END")
    if start < 0 or end < 0 or end < start:
        raise SystemExit(f"DEVICES_START/DEVICES_END markers not found in {DATABASE}")
    block = strip_comments(text[start + len("//DEVICES_START"):end])

    devices, seen = [], set()
    for entry in top_level_entries(block):
        manufacturer = field(entry, "manufacturer_name")
        model = field(entry, "model_name")
        desc = field(entry, "z2s_device_desc_id")
        if not desc or desc == DESC_PREFIX + "NULL":
            continue
        key = (manufacturer, model, desc)
        if key in seen:
            continue
        seen.add(key)
        devices.append(key)
    return devices


def md_escape(value: str) -> str:
    return value.replace("|", "\\|") if value else "*(empty)*"


def render(devices, version: str) -> str:
    devices = sorted(devices, key=lambda d: (d[1].lower(), d[0].lower(), d[2]))
    models = {d[1] for d in devices}
    drivers = {d[2] for d in devices}

    lines = [
        "# Supported devices",
        "",
        f"Generated from the device database of **{version}**: "
        f"{len(devices)} entries, {len(models)} model IDs, {len(drivers)} device drivers.",
        "",
        "Zigbee devices identify themselves with two values: the **model ID** "
        "(for example `TS0201`) and the **manufacturer name** (for example "
        "`_TZ3000_akqdg6g7`). The gateway needs both to match an entry below exactly. "
        "Many Tuya devices share one model ID, so always check the manufacturer name too. "
        "*(empty)* means the device reports no value there.",
        "",
        "The **driver** column is the gateway's internal device type; it decides "
        "which Supla channels the device gets.",
        "",
        "Your device is missing? Open an issue with its model ID, manufacturer name "
        "and, if it exists, its zigbee2mqtt page.",
        "",
        "| Model ID | Manufacturer name | Driver |",
        "| --- | --- | --- |",
    ]
    for manufacturer, model, desc in devices:
        driver = desc[len(DESC_PREFIX):] if desc.startswith(DESC_PREFIX) else desc
        lines.append(f"| `{md_escape(model)}` | `{md_escape(manufacturer)}` | `{driver}` |"
                     .replace("`*(empty)*`", "*(empty)*"))
    lines.append("")
    return "\n".join(lines)


def main():
    output = Path(sys.argv[1]) if len(sys.argv) > 1 else DEFAULT_OUTPUT
    if not output.is_absolute():
        output = Path.cwd() / output
    devices = load_devices()
    version = read_version()
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(render(devices, version), encoding="utf-8")
    print(f"{output}: {len(devices)} devices ({version})")


if __name__ == "__main__":
    main()
