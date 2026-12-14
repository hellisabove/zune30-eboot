#!/usr/bin/env python3
import struct
import os

targets = [
    ("nk.bin", "nk-flat.bin"),
    ("recovery.bin", "recovery-flat.bin"),
]

for in_file, out_file in targets:
    if not os.path.exists(in_file):
        print(f"[-] Skipping {in_file} (file not found)")
        continue

    d = open(in_file, "rb").read()

    # Verify the 7-byte Windows CE B000FF\n signature
    if d[:7] != b"B000FF\n":
        print(f"[!] {in_file} does not start with B000FF\\n header!")
        continue

    # Bytes 7..15 hold the 32-bit ImageStart and ImageLength
    img_start, img_len = struct.unpack_from("<II", d, 7)
    img = bytearray(img_len)

    o = 15
    entry_point = 0

    while o < len(d):
        addr, length, chk = struct.unpack_from("<III", d, o)
        o += 12

        # In B000FF, the termination record has addr == 0.
        # In standard WinCE, 'length' holds the entry point; in some tools, 'chk' holds it.
        if addr == 0:
            entry_point = length if length != 0 else chk
            break

        offset = addr - img_start
        # Extend buffer automatically if a record slightly exceeds declared img_len
        if offset + length > len(img):
            img.extend(b"\x00" * ((offset + length) - len(img)))

        img[offset : offset + length] = d[o : o + length]
        o += length

    open(out_file, "wb").write(img)

    print(f"[+] Converted {in_file} -> {out_file}")
    print(f"    Ghidra Base Address : 0x{img_start:08X}")
    print(f"    Image Size          : 0x{len(img):08X} ({len(img)} bytes)")
    print(f"    Entry Point         : 0x{entry_point:08X}")

    # Check for the Windows CE 'ECEC' TOC signature at offset 0x40
    if len(img) >= 0x48 and img[0x40:0x44] == b"ECEC":
        ptoc = struct.unpack_from("<I", img, 0x44)[0]
        print(f"    ROMHDR (pTOC) Addr  : 0x{ptoc:08X}\n")
    else:
        print()
