#!/usr/bin/env python3
"""
Convert a flat binary to a Windows CE B000FF record-based .bin image.

This is for the stock updater/download container only. The Zune 30
bootloader in NOR is a raw XIP image and is not B000FF; the direct NOR
helper writes the flat image without this tool.

Supports both template-based record reconstruction and standalone packing.
"""

import argparse
import struct
import sys
from pathlib import Path


def pack_with_template(flat_data: bytes, template_path: Path) -> bytes:
    """Repack flat binary using record layout of an existing .bin template."""
    tmpl = template_path.read_bytes()
    if tmpl[:7] != b"B000FF\n":
        raise ValueError(f"Template {template_path} is not a valid B000FF file")

    sig = tmpl[:7]
    img_start, img_len = struct.unpack_from("<II", tmpl, 7)

    out = bytearray()
    out.extend(sig)
    out.extend(struct.pack("<II", img_start, img_len))

    o = 15
    while o < len(tmpl):
        addr, length, chk = struct.unpack_from("<III", tmpl, o)
        o += 12
        if addr == 0:
            # Termination record: addr=0, length=EntryPoint, chk=0
            out.extend(struct.pack("<III", addr, length, chk))
            break

        offset = addr - img_start
        rec_data = flat_data[offset : offset + length]
        if len(rec_data) < length:
            rec_data = rec_data.ljust(length, b"\x00")

        rec_chk = sum(rec_data) & 0xFFFFFFFF
        out.extend(struct.pack("<III", addr, length, rec_chk))
        out.extend(rec_data)
        o += length

    return bytes(out)


def pack_standalone(flat_data: bytes, img_start: int, entry_point: int, chunk_size: int = 0) -> bytes:
    """Pack flat binary into B000FF format from scratch."""
    img_len = len(flat_data)
    out = bytearray()
    out.extend(b"B000FF\n")
    out.extend(struct.pack("<II", img_start, img_len))

    if chunk_size <= 0:
        chunk_size = img_len

    offset = 0
    while offset < img_len:
        cur_len = min(chunk_size, img_len - offset)
        chunk = flat_data[offset : offset + cur_len]
        rec_addr = img_start + offset
        rec_chk = sum(chunk) & 0xFFFFFFFF
        out.extend(struct.pack("<III", rec_addr, cur_len, rec_chk))
        out.extend(chunk)
        offset += cur_len

    # Termination record (dwRecAddr=0, dwRecLen=EntryPoint, dwRecChk=0)
    out.extend(struct.pack("<III", 0, entry_point, 0))
    return bytes(out)


def main():
    parser = argparse.ArgumentParser(description="Convert flat binary to Windows CE .bin (B000FF)")
    parser.add_argument("input", type=Path, help="Input flat binary file")
    parser.add_argument("output", type=Path, help="Output .bin file")
    parser.add_argument("--template", "-t", type=Path, default=None, help="Template .bin to mirror record layout")
    parser.add_argument("--start", "-s", type=lambda x: int(x, 0), default=0x80000000, help="Image start address (default: 0x80000000)")
    parser.add_argument("--entry", "-e", type=lambda x: int(x, 0), default=0x80002000, help="Entry point address (default: 0x80002000)")
    parser.add_argument("--chunk", "-c", type=lambda x: int(x, 0), default=0, help="Chunk size in bytes (0 = single record)")

    args = parser.parse_args()

    if not args.input.exists():
        print(f"[-] Input file not found: {args.input}", file=sys.stderr)
        sys.exit(1)

    flat_data = args.input.read_bytes()

    if args.template and args.template.exists():
        print(f"[+] Packing {args.input.name} using template {args.template.name}...")
        bin_data = pack_with_template(flat_data, args.template)
    else:
        print(f"[+] Packing {args.input.name} (Start=0x{args.start:08X}, Entry=0x{args.entry:08X})...")
        bin_data = pack_standalone(flat_data, args.start, args.entry, args.chunk)

    args.output.write_bytes(bin_data)
    print(f"[+] Wrote {len(bin_data)} bytes to {args.output}")


if __name__ == "__main__":
    main()
