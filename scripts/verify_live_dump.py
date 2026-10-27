#!/usr/bin/env python3
"""
Verify live NOR flash dump from Zune 30 against EBoot-flat.bin
and inspect HAB (High Assurance Boot) headers and structures.
"""

import struct
import sys
from pathlib import Path

BASE_DIR = Path(__file__).resolve().parent.parent
FLAT_REF = BASE_DIR / "firmware" / "EBoot-flat.bin"


def analyze_hab(data: bytes):
    print("\n--- HAB (High Assurance Boot) Inspection ---")
    
    # 1. Check Offset 0 (Boot Vector)
    v0 = struct.unpack_from("<I", data, 0)[0]
    print(f"Byte 0x0000: 0x{v0:08X}")
    if v0 == 0xEA0007FE:
        print("  -> Direct ARM Reset Branch (b 0x2000). Standard raw binary entry.")
    
    # 2. Check for IVT (Image Vector Table)
    # On i.MX31, IVT header format:
    # Tag: 0xD1, Length: 0x0020 (32 bytes), Version: 0x40 / 0x41
    # Little-endian uint32: 0x402000D1 or 0x412000D1
    ivt_found = False
    for off in [0x0, 0x400, 0x1000]:
        if off + 32 <= len(data):
            tag = data[off]
            hdr = struct.unpack_from("<I", data, off)[0]
            if tag == 0xD1:
                ivt_found = True
                print(f"  [!] Potential IVT found at offset 0x{off:X}: Header=0x{hdr:08X}")
                self_ptr, dcd_ptr, boot_data, csf_ptr = struct.unpack_from("<IIII", data, off + 4)
                print(f"      Self: 0x{self_ptr:08X}, DCD: 0x{dcd_ptr:08X}, CSF: 0x{csf_ptr:08X}")

    if not ivt_found:
        print("  [+] No IVT (Image Vector Table) detected.")
        print("  [+] HAB Secure Boot is NOT active on NOR Flash (Direct WEIM NOR Boot).")


def compare_dump(dump_path: Path):
    if not dump_path.exists():
        print(f"[-] Dump file not found: {dump_path}", file=sys.stderr)
        sys.exit(1)

    dump_data = dump_path.read_bytes()
    ref_data = FLAT_REF.read_bytes()

    print(f"[+] Loaded live dump: {dump_path} ({len(dump_data)} bytes)")
    print(f"[+] Loaded reference: {FLAT_REF} ({len(ref_data)} bytes)")

    analyze_hab(dump_data)

    print("\n--- Binary Parity Comparison ---")
    if len(dump_data) != len(ref_data):
        print(f"[!] Size mismatch: dump={len(dump_data)} vs ref={len(ref_data)}")
        min_len = min(len(dump_data), len(ref_data))
    else:
        min_len = len(dump_data)

    diffs = 0
    for i in range(0, min_len, 4):
        v_dump = struct.unpack_from("<I", dump_data, i)[0]
        v_ref = struct.unpack_from("<I", ref_data, i)[0]
        if v_dump != v_ref:
            if diffs < 10:
                print(f"  Diff @ 0x{i:05X}: Dump=0x{v_dump:08X} vs Ref=0x{v_ref:08X}")
            diffs += 1

    if diffs == 0 and len(dump_data) == len(ref_data):
        print("[+] SUCCESS: Dumped NOR Sector 0 is 100% BYTE-FOR-BYTE IDENTICAL to EBoot-flat.bin!")
    else:
        print(f"[!] Total 32-bit word differences: {diffs}")


if __name__ == "__main__":
    target = Path(sys.argv[1]) if len(sys.argv) > 1 else BASE_DIR / "firmware" / "EBoot-dump.bin"
    compare_dump(target)
