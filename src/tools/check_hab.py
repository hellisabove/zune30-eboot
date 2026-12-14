#!/usr/bin/env python3
"""
check_hab.py - decide from a Zune 30 image/dump whether Freescale HAB is
actually authenticating the bootloader.

Usage:
    python3 src/tools/check_hab.py firmware/EBoot-flat.bin
    python3 src/tools/check_hab.py nor_dump.bin --json

What it checks:
  1. The i.MX HAB Image Vector Table (IVT) header at the standard offsets
     (0x400 and 0x1000) and anywhere else in the image.
  2. The HAB Command Sequence File (CSF) header.
  3. Whether the image starts with an ARM branch (external/XIP boot) or
     with an IVT (internal boot).
  4. The two known EBoot MinCrypt signature-check branches and whether
     they are stock or patched.

This is a static check. It does not read the SoC fuses; see the on-device
section in docs/boot-security.md for that.

Provenance matters: firmware/EBoot-flat.bin is an update-package payload,
not a live NOR dump.  The verdict for that file describes that build.  Use
--compare with a live dump before flashing patch offsets derived from it.

    python3 src/tools/check_hab.py eboot-dump.bin --compare firmware/EBoot-flat.bin
"""

from __future__ import annotations

import argparse
import json
import struct
import sys
from pathlib import Path

IVT_TAG = 0xD1
CSF_TAG = 0xD7
HAB_VERSION = 0x40
IVT_LEN = 0x20

PATCH_SITES = (
    # (file offset, description)
    (0x249DC, "boot path: LaunchImage / flash->SDRAM signature check"),
    (0x25264, "update path: OEMPreDownload download/flash signature check"),
)

STOCK_BNE = 0x1A000001  # bne +1
PATCHED_B = 0xEA000001  # b +1


def u32le(data: bytes, off: int) -> int:
    return struct.unpack_from("<I", data, off)[0]


def find_tag(data: bytes, tag: int) -> list[int]:
    needle = bytes((tag, 0x00, IVT_LEN, HAB_VERSION))
    out = []
    pos = 0
    while True:
        pos = data.find(needle, pos)
        if pos < 0:
            return out
        out.append(pos)
        pos += 1


def parse_ivt(data: bytes, off: int) -> dict:
    return {
        "offset": off,
        "entry": u32le(data, off + 4),
        "dcd": u32le(data, off + 0x0C),
        "boot_data": u32le(data, off + 0x10),
        "self": u32le(data, off + 0x14),
        "csf": u32le(data, off + 0x18),
    }


def looks_like_branch(data: bytes) -> bool:
    if len(data) < 4:
        return False
    word = u32le(data, 0)
    # ARM B/BL: cond != 0xF, bits 27:25 == 101
    return (word >> 25) & 0x7 == 0b101 and (word >> 28) != 0xF


def branch_target(data: bytes) -> int:
    word = u32le(data, 0)
    imm = word & 0x00FFFFFF
    if imm & 0x00800000:
        imm -= 0x01000000
    return (imm << 2) + 8


def check_patches(data: bytes) -> list[dict]:
    out = []
    for off, desc in PATCH_SITES:
        if off + 4 > len(data):
            continue
        word = u32le(data, off)
        if word == STOCK_BNE:
            state = "stock (bne over the halt)"
        elif word == PATCHED_B:
            state = "patched (unconditional branch over the halt)"
        else:
            state = f"unexpected instruction 0x{word:08X}"
        out.append({"offset": f"0x{off:05X}", "description": desc,
                    "value": f"0x{word:08X}", "state": state})
    return out


def compare_images(primary: bytes, other: bytes) -> dict:
    n = min(len(primary), len(other))
    first = None
    count = 0
    for i in range(n):
        if primary[i] != other[i]:
            count += 1
            if first is None:
                first = i
    return {
        "primary_size": len(primary),
        "other_size": len(other),
        "common_prefix": n,
        "first_difference": None if first is None else f"0x{first:05X}",
        "difference_count_in_common_prefix": count,
        "identical_in_common_prefix": first is None,
    }


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("image", type=Path)
    ap.add_argument("--compare", type=Path,
                    help="second image (for example a live NOR dump) to "
                         "compare against the primary image")
    ap.add_argument("--json", action="store_true")
    args = ap.parse_args()

    data = args.image.read_bytes()
    result: dict = {
        "file": str(args.image),
        "size": len(data),
        "external_boot_branch": None,
        "ivt": [],
        "csf": [],
        "mincrypt_signature_blob": False,
        "patches": check_patches(data),
        "provenance_note": (
            "If this file came from an update package/CAB rather than a "
            "live NOR dump, the HAB and patch results describe that build, "
            "not necessarily the device. Compare with the live dump."
        ),
        "comparison": None,
        "verdict": "",
    }

    if args.compare:
        other = args.compare.read_bytes()
        result["comparison"] = {
            "other_file": str(args.compare),
            **compare_images(data, other),
            "other_patches": check_patches(other),
        }

    if looks_like_branch(data):
        result["external_boot_branch"] = {
            "first_word": f"0x{u32le(data, 0):08X}",
            "relative_target": f"0x{branch_target(data):X}",
        }

    for off in find_tag(data, IVT_TAG):
        if off + IVT_LEN <= len(data):
            result["ivt"].append(parse_ivt(data, off))

    result["csf"] = [
        {"offset": off} for off in find_tag(data, CSF_TAG)
        if off + IVT_LEN <= len(data)
    ]

    # Microsoft MinCrypt certificate/signature extension markers seen in
    # Zune EBoot.  These are NOT HAB structures even though some Motorola
    # CA subjects contain the string "HAB CA".
    markers = (b"MinCrypt", b"Motorola PKI", b"CSF CA", b"B000FF")
    result["mincrypt_signature_blob"] = any(m in data for m in markers)

    if result["ivt"]:
        standard = any(ivt["offset"] in (0x400, 0x1000)
                       for ivt in result["ivt"])
        if standard:
            result["verdict"] = (
                "IVT header at a standard boot offset. If this image is "
                "loaded by an internal boot ROM with HAB enabled, the ROM "
                "could authenticate it. Check the IVT/CSF pointers and the "
                "SoC fuses on the device."
            )
        else:
            result["verdict"] = (
                "IVT-looking header found at a non-standard offset. Treat "
                "this as a heuristic hit, not proof of HAB; the boot offset "
                "does not match 0x400/0x1000."
            )
    elif result["external_boot_branch"] is not None:
        result["verdict"] = (
            "No HAB IVT/CSF. The image starts with an ARM branch, which is "
            "the external/XIP boot layout used by the i.MX31. The boot ROM "
            "does not run on this path, so HAB is not verifying EBoot. "
            "Signature enforcement, if any, is Microsoft MinCrypt inside "
            "EBoot."
        )
    else:
        result["verdict"] = (
            "No HAB IVT/CSF found and no ARM reset branch recognised. "
            "This does not look like a HAB-authenticated i.MX boot image."
        )

    if args.json:
        print(json.dumps(result, indent=2))
    else:
        print(f"file: {result['file']} ({result['size']} bytes)")
        if result["external_boot_branch"]:
            b = result["external_boot_branch"]
            print(f"first instruction: {b['first_word']} "
                  f"(ARM branch, +{b['relative_target']})")
        print(f"HAB IVT: {len(result['ivt'])}")
        for ivt in result["ivt"]:
            print(f"  at 0x{ivt['offset']:X}: entry=0x{ivt['entry']:08X} "
                  f"dcd=0x{ivt['dcd']:08X} csf=0x{ivt['csf']:08X}")
        print(f"HAB CSF: {len(result['csf'])}")
        print(f"MinCrypt/certificate markers: "
              f"{result['mincrypt_signature_blob']}")
        print("EBoot signature-check branches:")
        for p in result["patches"]:
            print(f"  {p['offset']}  {p['value']}  {p['state']}")
            print(f"            {p['description']}")
        print()
        if result["comparison"]:
            c = result["comparison"]
            print(f"comparison with {c['other_file']}:")
            print(f"  sizes: {c['primary_size']} vs {c['other_size']}")
            print(f"  identical in common prefix: "
                  f"{c['identical_in_common_prefix']}")
            if not c["identical_in_common_prefix"]:
                print(f"  first difference: {c['first_difference']}")
                print(f"  differing bytes: "
                      f"{c['difference_count_in_common_prefix']}")
            print("  other image patch sites:")
            for p in c["other_patches"]:
                print(f"    {p['offset']}  {p['value']}  {p['state']}")
            print()
        print("provenance:", result["provenance_note"])
        print("verdict:", result["verdict"])

    return 0 if not result["ivt"] else 2


if __name__ == "__main__":
    sys.exit(main())
