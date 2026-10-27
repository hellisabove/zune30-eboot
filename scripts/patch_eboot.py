#!/usr/bin/env python3
"""
Patch Zune 30 EBoot firmware to bypass RSA signature checks on both
operating system images (nk.bin) and recovery images (recovery.bin).
Outputs both flat binary and Windows CE B000FF (.bin) container.
"""

import struct
from pathlib import Path
from flat2bin import pack_with_template, pack_standalone

BASE_DIR = Path(__file__).resolve().parent.parent
FLAT_INPUT = BASE_DIR / "firmware" / "EBoot-flat.bin"
TEMPLATE_BIN = Path("/home/nedi/Downloads/EBoot.bin")
FLAT_OUTPUT = BASE_DIR / "firmware" / "EBoot-patched-flat.bin"
BIN_OUTPUT = BASE_DIR / "firmware" / "EBoot-patched.bin"

# Patch targets in EBoot-flat.bin:
# 1. Boot-time signature verification branch (VA: 0x800249DC / PA: 0x880649DC)
#    Original: 0x1A000001 (bne 0x800249E8)
#    Patched:  0xEA000001 (b   0x800249E8)
OFFSET_BOOT_BRANCH = 0x0249DC

# 2. Flash/Recovery signature verification branch (VA: 0x80025264 / PA: 0x88065264)
#    Original: 0x1A000001 (bne 0x80025270)
#    Patched:  0xEA000001 (b   0x80025270)
OFFSET_FLASH_BRANCH = 0x025264

EXPECTED_ORIGINAL = 0x1A000001
PATCH_BRANCH = 0xEA000001


def patch_eboot():
    if not FLAT_INPUT.exists():
        raise FileNotFoundError(f"Cannot find input {FLAT_INPUT}")

    data = bytearray(FLAT_INPUT.read_bytes())
    assert len(data) == 0x40000, f"Unexpected EBoot size: {len(data)}"

    # Check and patch boot verification branch
    inst1 = struct.unpack_from("<I", data, OFFSET_BOOT_BRANCH)[0]
    if inst1 != EXPECTED_ORIGINAL and inst1 != PATCH_BRANCH:
        raise ValueError(f"Unexpected instruction at 0x{OFFSET_BOOT_BRANCH:X}: 0x{inst1:08X}")
    struct.pack_into("<I", data, OFFSET_BOOT_BRANCH, PATCH_BRANCH)
    print(f"[+] Patched boot verify branch @ offset 0x{OFFSET_BOOT_BRANCH:06X}: 0x{inst1:08X} -> 0x{PATCH_BRANCH:08X}")

    # Check and patch flash/recovery verification branch
    inst2 = struct.unpack_from("<I", data, OFFSET_FLASH_BRANCH)[0]
    if inst2 != EXPECTED_ORIGINAL and inst2 != PATCH_BRANCH:
        raise ValueError(f"Unexpected instruction at 0x{OFFSET_FLASH_BRANCH:X}: 0x{inst2:08X}")
    struct.pack_into("<I", data, OFFSET_FLASH_BRANCH, PATCH_BRANCH)
    print(f"[+] Patched flash verify branch @ offset 0x{OFFSET_FLASH_BRANCH:06X}: 0x{inst2:08X} -> 0x{PATCH_BRANCH:08X}")

    # Write patched flat binary
    FLAT_OUTPUT.write_bytes(data)
    print(f"[+] Saved flat binary: {FLAT_OUTPUT}")

    # Repack to Windows CE B000FF .bin
    if TEMPLATE_BIN.exists():
        bin_data = pack_with_template(data, TEMPLATE_BIN)
        print(f"[+] Repacked using template {TEMPLATE_BIN.name}")
    else:
        bin_data = pack_standalone(data, 0x80000000, 0x80002000)
        print(f"[+] Repacked using standalone packaging")

    BIN_OUTPUT.write_bytes(bin_data)
    print(f"[+] Saved Windows CE .bin container: {BIN_OUTPUT} ({len(bin_data)} bytes)")


if __name__ == "__main__":
    patch_eboot()
