#!/usr/bin/env python3
"""Extract Supla GUID/AuthKey from a Z2S GUI backup (spiffs_backup.bin).

Usage:  python3 z2s_extract_identity.py <ip>_spiffs_backup.bin

Scans the raw LittleFS image (current file AND stale blocks left by older
writes) for SuplaDevice KeyValue entries "guid" / "authkey"
(15 B key + type 0x05 BLOB + uint16 size 16 + 16 B value) and prints every
distinct pair. Paste the hex into Z2S GUI > Gateway > "Restore Supla
identity" (1.8.31+) or telnet CONFIG-RESTORE-IDENTITY <guid> <authkey> CONFIRM.

The output is a device credential: share it only with the gateway owner.
"""
import sys

KEY_SIZE = 15


def entries(img, name):
    key = name.encode() + b"\0" * (KEY_SIZE - len(name))
    hdr = key + b"\x05\x10\x00"
    out, i = [], img.find(hdr)
    while i >= 0:
        v = img[i + len(hdr): i + len(hdr) + 16]
        if len(v) == 16 and v not in (b"\0" * 16, b"\xff" * 16):
            out.append((i, v))
        i = img.find(hdr, i + 1)
    return out


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    img = open(sys.argv[1], "rb").read()
    guids, keys = entries(img, "guid"), entries(img, "authkey")
    if not guids or not keys:
        sys.exit("No guid/authkey entries found - identity not in this backup")
    # pair each guid with the nearest authkey (same config copy)
    pairs = {}
    for gi, g in guids:
        ai, a = min(keys, key=lambda k: abs(k[0] - gi))
        pairs.setdefault((g, a), []).append(gi)
    print(f"{len(guids)} guid / {len(keys)} authkey entries, "
          f"{len(pairs)} distinct pair(s):")
    for n, ((g, a), offs) in enumerate(pairs.items(), 1):
        print(f"\n#{n}  copies: {len(offs)}  first at 0x{offs[0]:x}")
        print(f"  GUID    {g.hex().upper()}")
        print(f"  AuthKey {a.hex().upper()}")
    if len(pairs) > 1:
        print("\nMore than one identity: compare the GUID with the one shown "
              "in Supla Cloud (device details) and use the matching pair.")


if __name__ == "__main__":
    main()
