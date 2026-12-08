#!/usr/bin/env python3
"""
Z2S firmware size report - what takes the flash space.

Build with a known build path, so the .elf and .map are easy to find:

  arduino-cli compile ./examples/Z2S_Gateway --library=. -b <FQBN> \
    --build-property "compiler.cpp.extra_flags=..." --build-path ./build

then:

  python3 tools/z2s_size_report.py ./build/Z2S_Gateway.ino.elf

Reports:
  1. flash use per source file: code, string literals, other constant data
  2. largest named objects in flash (tables, arrays, ...) - from nm
  3. longest string literals in flash (anonymous, so not in nm)

The toolchain tools (nm, objcopy) are looked up in ~/.arduino15 or can be
given with --nm / --objcopy.
"""

import argparse
import collections
import glob
import os
import re
import shutil
import subprocess
import sys
import tempfile


def find_tool(name, given):
    if given:
        return given
    for prefix in ("riscv32-esp-elf-", "xtensa-esp32s3-elf-", "xtensa-esp-elf-"):
        path = shutil.which(prefix + name)
        if path:
            return path
        hits = sorted(glob.glob(os.path.expanduser(
            f"~/.arduino15/packages/esp32/tools/*/*/bin/{prefix}{name}")))
        if hits:
            return hits[-1]
    return shutil.which(name)   # host tools as the last resort


def section_kind(name):
    if ".str1." in name or name.startswith(".rodata.str"):
        return "strings"
    if name.startswith((".text", ".literal", ".iram1", ".iram")):
        return "code"
    if name.startswith((".rodata", ".srodata", ".flash.rodata")):
        return "const"
    if name.startswith((".data", ".sdata", ".dram1")):
        return "data"
    return None   # bss, debug, ...


def short_file(path):
    # libZ2S_Library.a(z2s_web_gui.cpp.o) -> z2s_web_gui.cpp ; path/x.cpp.o -> x.cpp
    m = re.search(r"\(([^)]+)\)$", path)
    name = m.group(1) if m else os.path.basename(path)
    return re.sub(r"\.o$", "", name)


def parse_map(map_path):
    """Sizes of input sections per object file, from a GNU ld map."""
    sizes = collections.defaultdict(collections.Counter)
    in_memory_map = False
    pending = None
    line_re = re.compile(r"^\s+0x([0-9a-fA-F]+)\s+0x([0-9a-fA-F]+)\s+(\S.*)$")
    with open(map_path, errors="replace") as f:
        for line in f:
            if line.startswith("Linker script and memory map"):
                in_memory_map = True
                continue
            if not in_memory_map:
                continue
            # " .rodata.str1.4  0x... 0x... file" or name alone on its line
            m = re.match(r"^ (\.[^\s]+)(?:\s+0x([0-9a-fA-F]+)\s+0x([0-9a-fA-F]+)"
                         r"\s+(\S.*))?$", line.rstrip("\n"))
            if m:
                if m.group(2):
                    kind = section_kind(m.group(1))
                    size = int(m.group(3), 16)
                    if kind and size:
                        sizes[short_file(m.group(4))][kind] += size
                    pending = None
                else:
                    pending = m.group(1)
                continue
            if pending:
                m = line_re.match(line.rstrip("\n"))
                if m:
                    kind = section_kind(pending)
                    size = int(m.group(2), 16)
                    if kind and size:
                        sizes[short_file(m.group(3))][kind] += size
                pending = None
    return sizes


def named_objects(nm, elf, count):
    out = subprocess.run([nm, "-S", "--size-sort", "-C", elf],
                         capture_output=True, text=True).stdout
    objs = []
    for line in out.splitlines():
        parts = line.split(None, 3)
        if len(parts) == 4 and parts[2] in "rRdD":
            objs.append((int(parts[1], 16), parts[2], parts[3]))
    return sorted(objs, reverse=True)[:count]


def longest_strings(objcopy, elf, count, min_len):
    with tempfile.TemporaryDirectory() as tmp:
        out_bin = os.path.join(tmp, "rodata.bin")
        data = b""
        for sect in (".flash.rodata", ".rodata"):
            subprocess.run([objcopy, "-O", "binary", "--only-section", sect,
                            elf, out_bin], capture_output=True)
            if os.path.exists(out_bin) and os.path.getsize(out_bin):
                data = open(out_bin, "rb").read()
                break
    found = collections.Counter()
    for m in re.finditer(rb"[\x20-\x7e\t\r\n]{%d,}\x00" % min_len, data):
        found[m.group(0)[:-1].decode("ascii", "replace")] += 1
    total = sum(len(s) + 1 for s in found)
    return total, sorted(found.items(), key=lambda kv: -len(kv[0]))[:count]


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("elf", help="firmware .elf (the .map next to it is used)")
    ap.add_argument("--map", help="linker map, default: <elf without .elf>.map")
    ap.add_argument("--nm")
    ap.add_argument("--objcopy")
    ap.add_argument("--top", type=int, default=30, help="lines per list")
    ap.add_argument("--min-len", type=int, default=24,
                    help="shortest string shown in list 3")
    ap.add_argument("--filter", default="",
                    help="only files whose name contains this text (list 1)")
    args = ap.parse_args()

    map_path = args.map or re.sub(r"\.elf$", "", args.elf) + ".map"
    if not os.path.exists(map_path):
        cands = glob.glob(os.path.join(os.path.dirname(args.elf), "*.map"))
        map_path = cands[0] if cands else map_path
    nm = find_tool("nm", args.nm)
    objcopy = find_tool("objcopy", args.objcopy)

    print(f"elf: {args.elf}\nmap: {map_path}\nnm: {nm}\nobjcopy: {objcopy}\n")

    if os.path.exists(map_path):
        sizes = parse_map(map_path)
        rows = [(f, c) for f, c in sizes.items() if args.filter in f]
        rows.sort(key=lambda r: -(r[1]["code"] + r[1]["strings"] +
                                  r[1]["const"] + r[1]["data"]))
        print("1. Flash use per source file (bytes)")
        print(f"{'total':>9} {'code':>9} {'strings':>9} {'const':>9} "
              f"{'data':>7}  file")
        for f, c in rows[:args.top]:
            tot = c["code"] + c["strings"] + c["const"] + c["data"]
            print(f"{tot:9d} {c['code']:9d} {c['strings']:9d} "
                  f"{c['const']:9d} {c['data']:7d}  {f}")
        print("\n   Top files by string literals:")
        for f, c in sorted(rows, key=lambda r: -r[1]["strings"])[:15]:
            print(f"{c['strings']:9d}  {f}")
        print()
    else:
        print(f"(no map file at {map_path} - list 1 skipped)\n")

    if nm:
        print("2. Largest named constant/data objects")
        for size, typ, name in named_objects(nm, args.elf, args.top):
            print(f"{size:9d} {typ}  {name[:110]}")
        print()

    if objcopy:
        total, strings = longest_strings(objcopy, args.elf, args.top,
                                         args.min_len)
        print(f"3. Longest string literals in flash "
              f"(all strings >= {args.min_len} chars: {total} bytes)")
        for s, n in strings:
            shown = s.replace("\n", "\\n")
            print(f"{len(s) + 1:6d}  {shown[:120]}")


if __name__ == "__main__":
    sys.exit(main())
