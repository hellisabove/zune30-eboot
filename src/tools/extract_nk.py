#!/usr/bin/env python3
"""
extract_nk.py - convert a Windows CE B000FF nk.bin and extract its ROM
modules and ROM files.

Unlike the older hard-coded extractor, this parses the image's own ECEC /
ROMHDR to find the TOC, module count and file count, so it works with
different Zune 30 builds.

Usage:
    python3 src/tools/extract_nk.py firmware/nk.bin /tmp/nkroot
    python3 src/tools/extract_nk.py firmware/nk.bin /tmp/nkroot --manifest

Output:
    <out>/files/       ROM files (FILESentry)
    <out>/modules/     reconstructed PE modules (TOCentry)
    <out>/raw/         raw module sections
    <out>/manifest.json
"""

from __future__ import annotations

import argparse
import json
import os
import struct
import sys
from pathlib import Path

# The decompressor lives next to this script.
sys.path.insert(0, str(Path(__file__).resolve().parent))
from wincedecompr import CEDecompressROM  # noqa: E402


def u32(data: bytes, off: int) -> int:
    return struct.unpack_from("<I", data, off)[0]


def cstr(data: bytes, base: int, va: int) -> str:
    off = va - base
    if 0 <= off < len(data):
        end = data.find(b"\x00", off)
        if end != -1:
            return data[off:end].decode("ascii", errors="replace")
    return f"unk_0x{va:08X}"


def convert_b000ff(data: bytes) -> tuple[int, bytes, int]:
    if data[:7] != b"B000FF\n":
        raise ValueError("not a B000FF image")
    img_start, img_len = struct.unpack_from("<II", data, 7)
    img = bytearray(img_len)
    o = 15
    entry = 0
    while o + 12 <= len(data):
        addr, length, chk = struct.unpack_from("<III", data, o)
        o += 12
        if addr == 0:
            entry = length if length else chk
            break
        off = addr - img_start
        if off < 0:
            raise ValueError(f"record address 0x{addr:08X} below image start")
        if off + length > len(img):
            img.extend(b"\x00" * (off + length - len(img)))
        img[off:off + length] = data[o:o + length]
        o += length
    return img_start, bytes(img), entry


def build_pe(objcnt, imgflags, entryrva, vbase, submajor, subminor,
             stackmax, vsize, subsys, units, sections) -> bytes:
    hdr_size = 0x1000
    pe = bytearray(hdr_size)
    pe[0:2] = b"MZ"
    struct.pack_into("<I", pe, 0x3C, 0x40)
    struct.pack_into("<I", pe, 0x40, 0x00004550)  # PE\0\0
    struct.pack_into("<HHIIIHH", pe, 0x44, 0x01C0, objcnt, 0, 0, 0, 224,
                     imgflags | 0x2002)

    struct.pack_into(
        "<HBBIIIIIIIIIHHHHHHIIIIHHIIIIII", pe, 0x58,
        0x010B, 6, 0,
        sections[0][0] if sections else 0, 0, 0,
        entryrva,
        sections[0][1] if sections else 0,
        sections[1][1] if len(sections) > 1 else 0,
        vbase,
        0x1000, 0x1000,
        5, 0, 0, 0, submajor, subminor,
        0, vsize, hdr_size, 0, subsys, 0,
        stackmax, 0x1000, 0x100000, 0x1000,
        0, 16)

    for i in range(min(9, len(units))):
        rva, size = units[i]
        struct.pack_into("<II", pe, 0xB8 + i * 8, rva, size)

    sec_names = [b".text\0\0\0", b".data\0\0\0", b".pdata\0\0",
                 b".rsrc\0\0\0", b".reloc\0\0"]
    file_offset = hdr_size
    for s, (svsize, rva, psize, flags, sdata) in enumerate(sections):
        sec_hdr_off = 0x138 + s * 40
        name = sec_names[s] if s < len(sec_names) else f".sec{s}\0\0\0".encode()[:8]
        raw_size = (len(sdata) + 0x1FF) & ~0x1FF
        struct.pack_into("<8sIIIIIIHHI", pe, sec_hdr_off,
                         name, svsize, rva, raw_size, file_offset,
                         0, 0, 0, 0, flags)
        pe.extend(sdata + (b"\x00" * (raw_size - len(sdata))))
        file_offset += raw_size
    return bytes(pe)


def safe_name(name: str) -> str:
    return name.replace("\\", "_").replace("/", "_")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("nk", type=Path)
    ap.add_argument("out", type=Path)
    ap.add_argument("--manifest", action="store_true")
    args = ap.parse_args()

    raw = args.nk.read_bytes()
    image_start, img, entry = convert_b000ff(raw)
    print(f"[*] image_start=0x{image_start:08X} size=0x{len(img):X} "
          f"entry=0x{entry:08X}")

    if img[0x40:0x44] != b"ECEC":
        print("[-] no ECEC ROM header at 0x40", file=sys.stderr)
        return 1
    ptoc = u32(img, 0x44)
    romhdr = ptoc - image_start
    if not (0 <= romhdr < len(img)):
        print("[-] pTOC outside image", file=sys.stderr)
        return 1
    nummods = u32(img, romhdr + 0x10)
    numfiles = u32(img, romhdr + 0x30)
    physfirst = u32(img, romhdr + 0x08)
    physlast = u32(img, romhdr + 0x0C)
    toc = romhdr + 0x54
    print(f"[*] ROMHDR=0x{romhdr:X} physfirst=0x{physfirst:08X} "
          f"physlast=0x{physlast:08X}")
    print(f"[*] modules={nummods} files={numfiles} TOC=0x{toc:X}")

    files_dir = args.out / "files"
    mods_dir = args.out / "modules"
    raw_dir = args.out / "raw"
    files_dir.mkdir(parents=True, exist_ok=True)
    mods_dir.mkdir(parents=True, exist_ok=True)
    raw_dir.mkdir(parents=True, exist_ok=True)

    manifest = {
        "image_start": f"0x{image_start:08X}",
        "image_size": len(img),
        "entry": f"0x{entry:08X}",
        "romhdr": f"0x{romhdr:X}",
        "modules": [],
        "files": [],
    }

    # Modules
    for i in range(nummods):
        off = toc + i * 0x20
        if off + 0x20 > len(img):
            break
        attr, t1, t2, sz, name_ptr, e32_va, o32_va, load = \
            struct.unpack_from("<IIIIIIII", img, off)
        name = cstr(img, image_start, name_ptr)
        e32 = e32_va - image_start
        if not (0 <= e32 + 0x60 < len(img)):
            print(f"  [!] {name}: bad E32 pointer 0x{e32_va:08X}")
            continue
        objcnt, imgflags, entryrva, vbase, submajor, subminor, stackmax, \
            vsize, s14rva, s14sz = struct.unpack_from("<HHIIHHIIII", img, e32)
        units = []
        for u in range(9):
            units.append(struct.unpack_from("<II", img, e32 + 28 + u * 8))
        subsys = struct.unpack_from("<H", img, e32 + 28 + 9 * 8)[0]

        o32 = o32_va - image_start
        sections = []
        for s in range(objcnt):
            svsize, rva, psize, dataptr, realaddr, flags = \
                struct.unpack_from("<IIIIII", img, o32 + s * 24)
            sec_off = dataptr - image_start
            if not (0 <= sec_off <= len(img)):
                sdata = b""
            elif flags & 0x2000:
                blob = img[sec_off:sec_off + psize]
                out = bytearray(svsize)
                CEDecompressROM(blob, psize, out, svsize, 0, 1, 4096)
                sdata = bytes(out)
            else:
                sdata = img[sec_off:sec_off + min(svsize, psize)]
            sections.append((svsize, rva, psize, flags & ~0x2000, sdata))
            (raw_dir / f"{safe_name(name)}.sec{s}").write_bytes(sdata)

        pe = build_pe(objcnt, imgflags, entryrva, vbase, submajor, subminor,
                      stackmax, vsize, subsys, units, sections)
        (mods_dir / safe_name(name)).write_bytes(pe)

        m = {
            "index": i,
            "name": name,
            "attr": f"0x{attr:08X}",
            "size": sz,
            "load": f"0x{load:08X}",
            "vbase": f"0x{vbase:08X}",
            "entry_rva": f"0x{entryrva:08X}",
            "subsystem": subsys,
            "sections": objcnt,
            "pe_size": len(pe),
        }
        manifest["modules"].append(m)
        print(f"  [{i:03d}] {name:32s} load=0x{load:08X} "
              f"vbase=0x{vbase:08X} secs={objcnt} pe={len(pe)}")

    # Files
    files_off = toc + nummods * 0x20
    for i in range(numfiles):
        off = files_off + i * 0x1C
        if off + 0x1C > len(img):
            break
        attr, t1, t2, realsz, compsz, name_ptr, load = \
            struct.unpack_from("<IIIIIII", img, off)
        name = cstr(img, image_start, name_ptr)
        file_off = load - image_start
        blob = img[file_off:file_off + compsz]
        if compsz < realsz and compsz > 0:
            out = bytearray(realsz)
            CEDecompressROM(blob, compsz, out, realsz, 0, 1, 4096)
            data = bytes(out)
            compressed = True
        else:
            data = blob[:realsz]
            compressed = False
        (files_dir / safe_name(name)).write_bytes(data)
        f = {
            "index": i,
            "name": name,
            "attr": f"0x{attr:08X}",
            "real_size": realsz,
            "stored_size": compsz,
            "load": f"0x{load:08X}",
            "compressed": compressed,
        }
        manifest["files"].append(f)
        print(f"  [{i:02d}] {name:32s} real=0x{realsz:X} "
              f"stored=0x{compsz:X} {'compressed' if compressed else 'raw'}")

    if args.manifest:
        (args.out / "manifest.json").write_text(
            json.dumps(manifest, indent=2))
        print(f"[+] wrote {args.out / 'manifest.json'}")

    print(f"[+] extracted {len(manifest['modules'])} modules and "
          f"{len(manifest['files'])} files to {args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
