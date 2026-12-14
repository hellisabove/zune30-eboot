#!/usr/bin/env python3
"""
Windows CE 5.0 RomFS and Module Extractor for Zune 30 (nk-flat.bin).
Extracts all files (FILESentry) and PE modules (TOCentry) into sysroot/.
"""
import os
import sys
import struct
from wincedecompr import CEDecompressROM

BASE = 0x88201000
TOC_START = 0x00D80AB4
NUM_MODS = 128
NUM_FILES = 26

def get_cstring(data, va):
    off = va - BASE
    if 0 <= off < len(data):
        end = data.find(b"\x00", off)
        if end != -1:
            return data[off:end].decode("ascii", errors="replace")
    return f"unk_0x{va:08X}"

def build_pe(objcnt, imgflags, entryrva, vbase, submajor, subminor, stackmax, vsize, subsys, units, sections):
    hdr_size = 0x1000
    pe = bytearray(hdr_size)
    pe[0:2] = b"MZ"
    struct.pack_into("<I", pe, 0x3C, 0x40)
    struct.pack_into("<I", pe, 0x40, 0x00004550) # "PE\0\0"
    struct.pack_into("<HHIIIHH", pe, 0x44, 0x01C0, objcnt, 0, 0, 0, 224, imgflags | 0x2002)

    struct.pack_into("<HBBIIIIIIIIIHHHHHHIIIIHHIIIIII", pe, 0x58,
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
        0, 16
    )

    for i in range(min(9, len(units))):
        rva, size = units[i]
        struct.pack_into("<II", pe, 0xB8 + i * 8, rva, size)

    sec_names = [b".text\0\0\0", b".data\0\0\0", b".pdata\0\0", b".rsrc\0\0\0", b".reloc\0\0"]
    file_offset = hdr_size

    for s, (svsize, rva, psize, flags, sdata) in enumerate(sections):
        sec_hdr_off = 0x138 + s * 40
        name = sec_names[s] if s < len(sec_names) else f".sec{s}\0\0\0".encode()[:8]
        raw_size = (len(sdata) + 0x1FF) & ~0x1FF
        struct.pack_into("<8sIIIIIIHHI", pe, sec_hdr_off,
            name, svsize, rva, raw_size, file_offset, 0, 0, 0, 0, flags
        )
        pad = raw_size - len(sdata)
        pe.extend(sdata + (b"\x00" * pad))
        file_offset += raw_size

    return pe

def main():
    bin_path = sys.argv[1] if len(sys.argv) > 1 else "firmware/nk-flat.bin"
    out_dir = sys.argv[2] if len(sys.argv) > 2 else "sysroot"

    files_dir = os.path.join(out_dir, "files")
    mods_dir = os.path.join(out_dir, "modules")
    raw_dir = os.path.join(mods_dir, "raw_sections")
    reg_dir = os.path.join(out_dir, "registry")

    os.makedirs(files_dir, exist_ok=True)
    os.makedirs(mods_dir, exist_ok=True)
    os.makedirs(raw_dir, exist_ok=True)
    os.makedirs(reg_dir, exist_ok=True)

    print(f"[*] Reading {bin_path}...")
    with open(bin_path, "rb") as f:
        data = f.read()

    # 1. Extract FILESentry
    files_off = TOC_START + (NUM_MODS * 0x20)
    print(f"[*] Extracting {NUM_FILES} files from FILESentry (offset 0x{files_off:08X})...")
    for i in range(NUM_FILES):
        off = files_off + (i * 0x1C)
        attr, t1, t2, realsz, compsz, name_ptr, load_off = struct.unpack_from("<IIIIIII", data, off)
        name = get_cstring(data, name_ptr)
        file_off = load_off - BASE
        blob = data[file_off : file_off + compsz]

        if compsz < realsz:
            out_buf = bytearray(realsz)
            res = CEDecompressROM(blob, compsz, out_buf, realsz, 0, 1, 4096)
            out_data = bytes(out_buf)
            status = f"decompressed {compsz} -> {len(out_data)} B"
        else:
            out_data = blob[:realsz]
            status = f"uncompressed {len(out_data)} B"

        out_path = os.path.join(files_dir, name)
        with open(out_path, "wb") as f_out:
            f_out.write(out_data)

        if name == "default.fdf":
            with open(os.path.join(reg_dir, "default.fdf"), "wb") as f_reg:
                f_reg.write(out_data)

        print(f"  [{i+1:02d}/{NUM_FILES}] {name:30s} | {status}")

    # 2. Extract TOCentry modules
    print(f"\n[*] Extracting {NUM_MODS} modules from TOCentry (offset 0x{TOC_START:08X})...")
    for i in range(NUM_MODS):
        ent_off = TOC_START + (i * 0x20)
        attr, t1, t2, sz, name_ptr, e32_va, o32_va, load = struct.unpack_from("<IIIIIIII", data, ent_off)
        name = get_cstring(data, name_ptr)

        e32_off = e32_va - BASE
        objcnt, imgflags, entryrva, vbase, submajor, subminor, stackmax, vsize, s14rva, s14sz = struct.unpack_from("<HHIIHHIIII", data, e32_off)
        units = []
        for u in range(9):
            rva, size = struct.unpack_from("<II", data, e32_off + 28 + u * 8)
            units.append((rva, size))
        subsys = struct.unpack_from("<H", data, e32_off + 28 + 9 * 8)[0]

        sections = []
        o32_off = o32_va - BASE
        for s in range(objcnt):
            svsize, rva, psize, dataptr, realaddr, flags = struct.unpack_from("<IIIIII", data, o32_off + s * 24)
            sec_off = dataptr - BASE
            if flags & 0x2000:
                sec_blob = data[sec_off : sec_off + psize]
                decomp = bytearray(svsize)
                CEDecompressROM(sec_blob, psize, decomp, svsize, 0, 1, 4096)
                sdata = bytes(decomp)
            else:
                sdata = data[sec_off : sec_off + min(svsize, psize)]

            sections.append((svsize, rva, psize, flags & ~0x2000, sdata))

            # Dump raw section
            raw_sec_path = os.path.join(raw_dir, f"{name}.sec{s}")
            with open(raw_sec_path, "wb") as f_sec:
                f_sec.write(sdata)

        # Reconstruct PE
        pe_bytes = build_pe(objcnt, imgflags, entryrva, vbase, submajor, subminor, stackmax, vsize, subsys, units, sections)
        pe_path = os.path.join(mods_dir, name)
        with open(pe_path, "wb") as f_pe:
            f_pe.write(pe_bytes)

        comp_count = sum(1 for s in sections if s[2] < s[0])
        print(f"  [{i+1:03d}/{NUM_MODS}] {name:24s} | {objcnt} sections | PE size: {len(pe_bytes):7d} B")

    print(f"\n[+] Extraction complete! All files saved to {out_dir}/")

if __name__ == "__main__":
    main()
