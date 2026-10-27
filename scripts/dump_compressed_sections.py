#!/usr/bin/env python3
"""
Dumps all compressed o32_rom sections from nk-flat.bin and parses their
CECompress 4KB page block table headers.
Usage: python3 dump_compressed_sections.py nk-flat.bin <BaseAddrHex>
"""
import os
import sys
import struct

IMAGE_SCN_COMPRESSED = 0x00002000

def read_cstring(data, offset):
    end = data.find(b"\x00", offset)
    return data[offset:end].decode("ascii", errors="replace")

def parse_cecompress_table(blob):
    """
    Parses the Windows CE compressed section block table at o32_dataptr.
    Returns (uncompressed_len, list_of_compressed_page_slices).
    """
    if len(blob) < 6:
        return 0, []
    # First 3 bytes = 24-bit uncompressed length; 4th byte = flag/version
    hdr_val = struct.unpack_from("<I", blob, 0)[0]
    uncomp_len = hdr_val & 0x00FFFFFF
    num_pages = (uncomp_len + 4095) // 4096

    # Table has (num_pages + 1) 24-bit (3-byte) end-offsets starting at byte 3
    offsets = []
    pos = 3
    for _ in range(num_pages + 1):
        if pos + 3 > len(blob):
            break
        b0, b1, b2 = blob[pos], blob[pos + 1], blob[pos + 2]
        offsets.append(b0 | (b1 << 8) | (b2 << 16))
        pos += 3

    pages = []
    for i in range(len(offsets) - 1):
        start, end = offsets[i], offsets[i + 1]
        pages.append(blob[start:end])
    return uncomp_len, pages

def main():
    if len(sys.argv) < 3:
        print(f"Usage: {sys.argv[0]} nk-flat.bin 0x80001000")
        sys.exit(1)

    flat_path = sys.argv[1]
    img_base = int(sys.argv[2], 16)
    data = open(flat_path, "rb").read()

    if data[0x40:0x44] != b"ECEC":
        raise ValueError("ECEC signature not found at offset 0x40!")

    ptoc_va = struct.unpack_from("<I", data, 0x44)[0]
    ptoc_off = ptoc_va - img_base

    physfirst, physlast, nummods = struct.unpack_from("<III", data, ptoc_off + 0x08)
    toc_off = ptoc_off + 0x54

    os.makedirs("compressed_sections", exist_ok=True)

    for i in range(nummods):
        ent_off = toc_off + (i * 0x20)
        name_va, e32_va, o32_va, load_va = struct.unpack_from("<IIII", data, ent_off + 0x10)
        mod_name = read_cstring(data, name_va - img_base)

        e32_off = e32_va - img_base
        obj_cnt = struct.unpack_from("<H", data, e32_off)[0]
        vbase = struct.unpack_from("<I", data, e32_off + 0x08)[0]

        o32_off = o32_va - img_base
        for s in range(obj_cnt):
            shdr = o32_off + (s * 0x18)
            vsize, rva, psize, dataptr, realaddr, flags = struct.unpack_from("<IIIIII", data, shdr)

            if (flags & IMAGE_SCN_COMPRESSED) and (physfirst <= dataptr < physlast):
                blob_off = dataptr - img_base
                blob = data[blob_off : blob_off + psize]
                uncomp_len, pages = parse_cecompress_table(blob)
                target_va = vbase + rva if rva < vbase else rva

                out_file = f"compressed_sections/{mod_name}_sec{s}_0x{target_va:08X}.cecomp"
                open(out_file, "wb").write(blob)
                print(
                    f"[+] {mod_name:18s} sec{s} | Target VA: 0x{target_va:08X} | "
                    f"Compressed: {psize:6d} B -> Uncompressed: {uncomp_len:6d} B ({len(pages)} 4KB pages)"
                )

if __name__ == "__main__":
    main()
