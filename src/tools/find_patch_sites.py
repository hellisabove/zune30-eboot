#!/usr/bin/env python3
"""
find_patch_sites.py - locate the two MinCrypt signature-check branches in a
Zune 30 EBoot image, independent of the build's exact offsets.

The pattern around each check is:

    e3500000   cmp  r0, #0
    1a000001   bne  +1          <- stock
    e3e0000c   mvn  r0, #12     (0xFFFFFFF3)
    eb......   bl   <halt>

Patched form has `ea000001` (`b +1`) instead of `1a000001`.

Usage:
    python3 src/tools/find_patch_sites.py eboot-dump.bin
    python3 src/tools/find_patch_sites.py eboot-dump.bin --patch EBoot-patched-flat.bin
    python3 src/tools/find_patch_sites.py nor-dump.bin --base 0x88040000

A 2 MiB live NOR dump is also accepted; EBoot is at offset 0.
"""

from __future__ import annotations

import argparse
import hashlib
import struct
import sys
from pathlib import Path

STOCK = bytes.fromhex("000050e3 0100001a 0c00e0e3")
PATCHED = bytes.fromhex("000050e3 010000ea 0c00e0e3")
PATCH_WORD_STOCK = 0x1A000001
PATCH_WORD_NEW = 0xEA000001


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def scan(data: bytes) -> list[dict]:
    hits = []
    for off in range(0, len(data) - len(STOCK) + 1):
        chunk = data[off:off + len(STOCK)]
        if chunk == STOCK:
            state = "stock"
        elif chunk == PATCHED:
            state = "patched"
        else:
            continue
        hits.append({
            "offset": off,
            "state": state,
            "bne_word": struct.unpack_from("<I", data, off + 4)[0],
            "next_word": struct.unpack_from("<I", data, off + 8)[0],
        })
    return hits


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("image", type=Path)
    ap.add_argument("--base", type=lambda x: int(x, 0), default=0x88040000,
                    help="linked VA of image offset 0 (default 0x88040000)")
    ap.add_argument("--patch", type=Path, default=None,
                    help="write a patched copy to this path")
    ap.add_argument("--expect", type=int, default=2,
                    help="expected number of sites (default 2)")
    args = ap.parse_args()

    data = bytearray(args.image.read_bytes())
    hits = scan(data)
    print(f"file: {args.image} ({len(data)} bytes)")
    print(f"sha256: {sha256(data)}")
    print(f"base: 0x{args.base:08X}")
    print(f"sites: {len(hits)}")

    for h in hits:
        print(f"  bne file 0x{h['offset'] + 4:05X}  "
              f"VA 0x{args.base + h['offset'] + 4:08X}  "
              f"{h['state']}  (word 0x{h['bne_word']:08X}, "
              f"cmp at 0x{h['offset']:05X}, next 0x{h['next_word']:08X})")

    if len(hits) != args.expect:
        print(f"[-] expected {args.expect} sites, found {len(hits)}",
              file=sys.stderr)
        return 2

    if args.patch:
        out = bytearray(data)
        for h in hits:
            if h["state"] == "stock":
                off = h["offset"] + 4
                out[off:off + 4] = struct.pack("<I", PATCH_WORD_NEW)
        args.patch.write_bytes(out)
        print(f"[+] wrote {args.patch} ({len(out)} bytes)")
        print(f"[+] sha256: {sha256(out)}")

    return 0


if __name__ == "__main__":
    sys.exit(main())
