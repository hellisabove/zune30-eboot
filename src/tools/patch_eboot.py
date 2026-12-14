#!/usr/bin/env python3
"""
patch_eboot.py - apply the two MinCrypt signature-check bypasses to a Zune 30
EBoot flat image and optionally repack it as a B000FF stock-updater image.

The NOR-resident EBoot is a raw flat XIP image, not B000FF. The direct NOR
helper flashes the flat output; only the stock updater needs --bin-out.

Patches (flat image offsets):
    0x249DC : 1A 00 00 1A (bne) -> 01 00 00 EA (b)   boot path
    0x25264 : 1A 00 00 1A (bne) -> 01 00 00 EA (b)   update/flash path

The patched image no longer enforces the Microsoft MinCrypt RSA signature.
It still needs to be written to NOR through JTAG, a programmer, or an
exploit running from SDRAM; the stock updater refuses it.

Usage:
    python3 src/tools/patch_eboot.py firmware/EBoot-flat.bin
    python3 src/tools/patch_eboot.py firmware/EBoot-flat.bin \
        --flat-out firmware/EBoot-patched-flat.bin \
        --bin-out firmware/EBoot-patched.bin

    # Match the record layout of a stock EBoot.bin (recommended if you have it)
    python3 src/tools/patch_eboot.py firmware/EBoot-flat.bin \
        --template EBoot.bin --bin-out firmware/EBoot-patched.bin
"""

from __future__ import annotations

import argparse
import hashlib
import struct
import sys
from pathlib import Path

STOCK = b"\x01\x00\x00\x1a"   # bne +1
PATCH = b"\x01\x00\x00\xea"   # b +1

PATCHES = (
    (0x249DC, "boot path (LaunchImage -> NK signature check)"),
    (0x25264, "update path (OEMPreDownload flash signature check)"),
)


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def pack_standalone(flat: bytes, img_start: int, entry: int,
                    chunk: int = 0) -> bytes:
    img_len = len(flat)
    out = bytearray(b"B000FF\n")
    out += struct.pack("<II", img_start, img_len)
    if chunk <= 0:
        chunk = img_len
    off = 0
    while off < img_len:
        cur = min(chunk, img_len - off)
        rec = flat[off:off + cur]
        out += struct.pack("<III", img_start + off, cur, sum(rec) & 0xFFFFFFFF)
        out += rec
        off += cur
    out += struct.pack("<III", 0, entry, 0)
    return bytes(out)


def pack_with_template(flat: bytes, template: bytes) -> bytes:
    if template[:7] != b"B000FF\n":
        raise ValueError("template is not a B000FF image")
    img_start, img_len = struct.unpack_from("<II", template, 7)
    out = bytearray(template[:15])
    o = 15
    while o < len(template):
        addr, length, chk = struct.unpack_from("<III", template, o)
        o += 12
        if addr == 0:
            out += struct.pack("<III", addr, length, chk)
            break
        if addr < img_start:
            raise ValueError(f"record address 0x{addr:X} below image start")
        off = addr - img_start
        rec = flat[off:off + length]
        if len(rec) < length:
            rec = rec.ljust(length, b"\x00")
        out += struct.pack("<III", addr, length, sum(rec) & 0xFFFFFFFF)
        out += rec
        o += length
    return bytes(out)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("input", type=Path, help="stock flat EBoot image")
    ap.add_argument("--flat-out", type=Path,
                    default=Path("firmware/EBoot-patched-flat.bin"))
    ap.add_argument("--bin-out", type=Path, default=None,
                    help="optional B000FF output path")
    ap.add_argument("--template", type=Path, default=None,
                    help="stock EBoot.bin used as a record-layout template")
    ap.add_argument("--start", type=lambda x: int(x, 0), default=0x80000000,
                    help="B000FF ImageStart for flash images (default 0x80000000)")
    ap.add_argument("--entry", type=lambda x: int(x, 0), default=0x80002000,
                    help="B000FF entry point (default 0x80002000)")
    ap.add_argument("--chunk", type=lambda x: int(x, 0), default=0,
                    help="record chunk size for standalone packing (0 = single)")
    args = ap.parse_args()

    data = bytearray(args.input.read_bytes())
    if len(data) < 0x40000:
        print("[-] input is smaller than the 256 KiB EBoot partition",
              file=sys.stderr)
        return 1

    print(f"[*] input : {args.input}")
    print(f"[*] sha256: {sha256(data)}")

    for off, desc in PATCHES:
        cur = bytes(data[off:off + 4])
        if cur == PATCH:
            print(f"[=] 0x{off:05X} already patched ({desc})")
            continue
        if cur != STOCK:
            print(f"[-] 0x{off:05X}: unexpected bytes {cur.hex()}, refusing",
                  file=sys.stderr)
            return 1
        data[off:off + 4] = PATCH
        print(f"[+] 0x{off:05X}: {cur.hex()} -> {PATCH.hex()} ({desc})")

    args.flat_out.parent.mkdir(parents=True, exist_ok=True)
    args.flat_out.write_bytes(data)
    print(f"[+] flat : {args.flat_out} ({len(data)} bytes)")
    print(f"[+] sha256: {sha256(data)}")

    if args.bin_out:
        if args.template:
            bin_data = pack_with_template(bytes(data), args.template.read_bytes())
            print(f"[+] packed with template {args.template}")
        else:
            bin_data = pack_standalone(bytes(data), args.start, args.entry,
                                       args.chunk)
        args.bin_out.parent.mkdir(parents=True, exist_ok=True)
        args.bin_out.write_bytes(bin_data)
        print(f"[+] bin  : {args.bin_out} ({len(bin_data)} bytes)")

    print("[*] verify with: python3 src/tools/check_hab.py "
          f"{args.flat_out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
