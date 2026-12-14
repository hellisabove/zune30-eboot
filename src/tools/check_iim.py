#!/usr/bin/env python3
"""
check_iim.py - decode an i.MX31 IIM page dumped by the Zune helper app.

Usage:
    python3 src/tools/check_iim.py iim-dump.bin

The helper app maps physical 0x5001C000 (4 KiB) and writes it to
iim-dump.bin.  This script prints the control/status registers and both
fuse banks.

Important: the i.MX31 IIM fuse map does not contain an i.MX6-style
SEC_CONFIG HAB "close" fuse.  This script therefore reports the chip ID /
revision and the raw fuse words, not a HAB on/off verdict.  The HAB verdict
comes from the EBoot dump (no IVT/CSF) and the external-boot path; see
src/tools/check_hab.py and docs/boot-security.md.
"""

from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

IIM_BASE = 0x5001C000
NAMES = {
    0x00: "IIM_STAT",
    0x04: "IIM_STATM",
    0x08: "IIM_ERR",
    0x0C: "IIM_EMASK",
    0x10: "IIM_FCTL",
    0x14: "IIM_UA",
    0x18: "IIM_LA",
    0x1C: "IIM_SDAT",
    0x20: "IIM_PREV",
    0x24: "IIM_SREV",
    0x28: "IIM_PREG_P",
    0x2C: "IIM_SCS0",
    0x30: "IIM_SCS1",
    0x34: "IIM_SCS2",
    0x38: "IIM_SCS3",
}

SIG_NAMES = {
    0x01: "i.MX31",
    0x02: "i.MX31L?",
    0x03: "i.MX35?",
}


def u32(data: bytes, off: int) -> int:
    return struct.unpack_from("<I", data, off)[0]


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("dump", type=Path)
    ap.add_argument("--json", action="store_true")
    args = ap.parse_args()

    data = args.dump.read_bytes()
    if len(data) < 0x1000:
        print(f"[-] {args.dump} is shorter than 4 KiB", file=sys.stderr)
        return 1

    regs = {name: u32(data, off) for off, name in NAMES.items()}
    prev = regs["IIM_PREV"]
    sig = (prev >> 3) & 0x1F
    srev = regs["IIM_SREV"] & 0xFF
    banks = {
        "bank0": [u32(data, 0x800 + 4 * i) for i in range(32)],
        "bank1": [u32(data, 0xC00 + 4 * i) for i in range(32)],
    }

    # Best-effort SJC decode.  The i.MX25/i.MX35 IIM fuse map places
    # SJC_DISABLE at bank0 word 4 bit 7 and JTAG_SMODE[1:0] at bits 6:5.
    # The i.MX31 layout is very likely the same family layout, but confirm
    # against the i.MX31 RM IIM chapter before trusting or burning anything.
    bank0_word4 = banks["bank0"][4]
    sjc_disable = (bank0_word4 >> 7) & 0x1
    jtag_smode = (bank0_word4 >> 5) & 0x3
    jtag_scc = (bank0_word4 >> 4) & 0x1
    jtag_heo = (bank0_word4 >> 3) & 0x1
    if sjc_disable:
        sjc_mode = "JTAG disabled (SJC_DISABLE=1)"
    elif jtag_smode == 0:
        sjc_mode = "JTAG enabled (Mode 3 / low security)"
    elif jtag_smode == 1:
        sjc_mode = "Secure JTAG (Mode 2, challenge/response)"
    elif jtag_smode == 3:
        sjc_mode = "No Debug (Mode 1 / maximum security)"
    else:
        sjc_mode = "reserved JTAG_SMODE value"
    sjc = {
        "bank0_word4": f"0x{bank0_word4:08X}",
        "sjc_disable": sjc_disable,
        "jtag_smode": jtag_smode,
        "jtag_scc": jtag_scc,
        "jtag_heo": jtag_heo,
        "mode": sjc_mode,
        "note": ("Best-effort i.MX25/i.MX35 IIM layout; verify the i.MX31 "
                 "RM fuse map before relying on JTAG."),
    }

    out = {
        "file": str(args.dump),
        "registers": {f"0x{off:02X}": {"name": NAMES[off], "value": f"0x{regs[NAMES[off]]:08X}"}
                      for off in NAMES},
        "chip_signature": f"0x{sig:02X}",
        "chip": SIG_NAMES.get(sig, "unknown"),
        "silicon_revision": f"0x{srev:02X}",
        "bank0": [f"0x{v:08X}" for v in banks["bank0"]],
        "bank1": [f"0x{v:08X}" for v in banks["bank1"]],
        "sjc_jtag": sjc,
        "note": ("i.MX31 has no SEC_CONFIG HAB close fuse; use the EBoot dump "
                 "for the HAB verdict.  The SJC/JTAG decode is best-effort."),
    }

    if args.json:
        import json
        print(json.dumps(out, indent=2))
        return 0

    print(f"file: {args.dump} ({len(data)} bytes)")
    print("control/status:")
    for off in sorted(NAMES):
        print(f"  0x{IIM_BASE + off:08X}  {NAMES[off]:10s} = "
              f"0x{regs[NAMES[off]]:08X}")
    print()
    print(f"IIM_PREV signature bits [7:3] = 0x{sig:02X} "
          f"({out['chip']})")
    print(f"IIM_SREV silicon revision      = 0x{srev:02X}")
    print()
    print(f"SJC/JTAG (best-effort bank0[4] = 0x{bank0_word4:08X}):")
    print(f"  SJC_DISABLE = {sjc_disable}")
    print(f"  JTAG_SMODE  = {jtag_smode}")
    print(f"  JTAG_SCC    = {jtag_scc}")
    print(f"  JTAG_HEO    = {jtag_heo}")
    print(f"  => {sjc_mode}")
    print(f"  note: {sjc['note']}")
    print()
    for bank, words in banks.items():
        print(f"{bank}:")
        for i in range(0, 32, 4):
            row = " ".join(f"{w:08X}" for w in words[i:i + 4])
            print(f"  [{i:02d}] {row}")
    print()
    print(out["note"])
    return 0


if __name__ == "__main__":
    sys.exit(main())
