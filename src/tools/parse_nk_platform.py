#!/usr/bin/env python3
"""
parse_nk_platform.py - extract the Zune 30 Tier-0 platform data from nk.bin.

This parses the nk.exe module inside a Windows CE B000FF nk.bin and emits:

  - OEMAddressTable
  - early startup register writes (CCM, AIPS, SPBA, WEIM, GPIO, ESDCTL)
  - the full IOMUXC SW_MUX_CTL / SW_PAD_CTL table
  - GPIO default direction/data values

The code assumes the Zune 30 / i.MX31 nk.exe layout (ARMv4I, load 0x88200000).
It reads the image's own ROMHDR/TOC, so the module address is not hard-coded.

Usage:
    python3 src/tools/parse_nk_platform.py firmware/nk.bin src/platform/zune30
    python3 src/tools/parse_nk_platform.py firmware/nk.bin src/platform/zune30 --json
"""

from __future__ import annotations

import argparse
import csv
import json
import struct
import sys
from pathlib import Path

from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM, CS_MODE_LITTLE_ENDIAN

sys.path.insert(0, str(Path(__file__).resolve().parent))
from extract_nk import convert_b000ff  # noqa: E402


def u32(data: bytes, off: int) -> int:
    return struct.unpack_from("<I", data, off)[0]


def cstr(data: bytes, base: int, va: int) -> str:
    off = va - base
    if 0 <= off < len(data):
        end = data.find(b"\x00", off)
        if end != -1:
            return data[off:end].decode("ascii", errors="replace")
    return ""


def find_module(img: bytes, image_start: int, name: str) -> tuple[int, int]:
    ptoc = u32(img, 0x44) - image_start
    nummods = u32(img, ptoc + 0x10)
    toc = ptoc + 0x54
    for i in range(nummods):
        off = toc + i * 0x20
        attr, t1, t2, sz, name_ptr, e32, o32, load = \
            struct.unpack_from("<IIIIIIII", img, off)
        if cstr(img, image_start, name_ptr).lower() == name.lower():
            return load, sz
    raise SystemExit(f"module {name} not found")


def find_oem_address_table(nk: bytes, base: int) -> list[tuple[int, int, int]]:
    # Typical first entries: 0x88000000, 0x80000000, 0x40000000.
    for off in range(0x1000, min(len(nk) - 12, 0x4000), 4):
        if u32(nk, off) != 0x88000000:
            continue
        if u32(nk, off + 4) != 0x80000000:
            continue
        if u32(nk, off + 8) != 0x40:
            continue
        entries = []
        p = off
        while p + 12 <= len(nk):
            va, pa, mb = struct.unpack_from("<III", nk, p)
            if va == 0 and pa == 0 and mb == 0:
                break
            entries.append((va, pa, mb))
            p += 12
        return entries
    return []


def startup_writes(nk: bytes, base: int, start: int, end: int) -> list[dict]:
    md = Cs(CS_ARCH_ARM, CS_MODE_ARM | CS_MODE_LITTLE_ENDIAN)
    regs: dict[str, int] = {}
    out = []
    code = nk[start:end]
    for ins in md.disasm(code, base + start):
        m, op = ins.mnemonic, ins.op_str
        if m == "ldr" and "[pc," in op:
            try:
                reg = op.split(",")[0].strip()
                imm = int(op.split("#")[1].rstrip("]"), 0)
                val = u32(nk, (ins.address + 8 + imm) - base)
                regs[reg] = val
            except Exception:
                pass
        elif m == "ldr" and op.startswith("r"):
            # Load from MMIO: value is not statically known.
            try:
                reg = op.split(",")[0].strip()
                regs[reg] = None
            except Exception:
                pass
        elif m in ("mov", "mvn") and op.startswith("r"):
            try:
                parts = [p.strip() for p in op.split(",")]
                reg = parts[0]
                if parts[1].startswith("#"):
                    imm = int(parts[1][1:], 0)
                    if m == "mvn":
                        imm = (~imm) & 0xFFFFFFFF
                    regs[reg] = imm
                else:
                    regs[reg] = regs.get(parts[1])
            except Exception:
                pass
        elif m in ("orr", "bic", "and", "eor", "add", "sub") and op.startswith("r"):
            try:
                parts = [p.strip() for p in op.split(",")]
                rd = parts[0]
                rn = parts[1]
                a = regs.get(rn)
                if len(parts) > 2:
                    b = (int(parts[2][1:], 0) if parts[2].startswith("#")
                         else regs.get(parts[2]))
                else:
                    b = None
                if a is None or b is None:
                    regs[rd] = None
                elif m == "orr":
                    regs[rd] = (a | b) & 0xFFFFFFFF
                elif m == "bic":
                    regs[rd] = (a & ~b) & 0xFFFFFFFF
                elif m == "and":
                    regs[rd] = (a & b) & 0xFFFFFFFF
                elif m == "eor":
                    regs[rd] = (a ^ b) & 0xFFFFFFFF
                elif m == "add":
                    regs[rd] = (a + b) & 0xFFFFFFFF
                elif m == "sub":
                    regs[rd] = (a - b) & 0xFFFFFFFF
            except Exception:
                pass
        elif m in ("str", "strh", "strb") and op.startswith("r"):
            try:
                reg = op.split(",")[0].strip()
                mem = op.split("[", 1)[1].rstrip("]")
                parts = [p.strip() for p in mem.split(",")]
                base_reg = parts[0]
                off = 0
                if len(parts) > 1 and parts[1].startswith("#"):
                    off = int(parts[1][1:], 0)
                val = regs.get(reg)
                out.append({
                    "va": ins.address,
                    "base_reg": base_reg,
                    "base": regs.get(base_reg, 0) or 0,
                    "offset": off,
                    "value": None if val is None else (val & 0xFFFFFFFF),
                    "width": {"str": 32, "strh": 16, "strb": 8}[m],
                    "mnemonic": m,
                })
            except Exception:
                pass
    return out


def write_csv(path: Path, rows: list[dict], fields: list[str]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=fields)
        w.writeheader()
        for r in rows:
            w.writerow(r)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("nk", type=Path)
    ap.add_argument("out", type=Path)
    ap.add_argument("--json", action="store_true")
    args = ap.parse_args()

    image_start, img, entry = convert_b000ff(args.nk.read_bytes())
    load, size = find_module(img, image_start, "nk.exe")
    nk = img[load - image_start: load - image_start + size]
    print(f"[*] nk.exe load=0x{load:08X} size=0x{size:X}")

    oem = find_oem_address_table(nk, load)
    print(f"[*] OEMAddressTable: {len(oem)} entries")

    writes = startup_writes(nk, load, 0x1000, 0x1940)
    print(f"[*] startup writes: {len(writes)}")

    # Optional pad-name map (pad index -> MX31_PIN_*), shipped alongside
    # the generated CSVs.
    pad_names: dict[int, str] = {}
    pad_names_path = args.out / "pad-names.txt"
    if pad_names_path.exists():
        for line in pad_names_path.read_text().splitlines():
            parts = line.split("\t")
            if len(parts) == 2 and parts[0].strip().isdigit():
                pad_names[int(parts[0])] = parts[1].strip()

    # IOMUXC table
    iomux = []
    for w in writes:
        if w["base"] != 0x43FAC000:
            continue
        off = w["offset"]
        kind = "other"
        pad = None
        if 0x0C <= off <= 0x150:
            kind = "mux"
            pad = (off - 0x0C) // 4
        elif 0x154 <= off <= 0x308:
            kind = "pad"
            pad = (off - 0x154) // 4
        iomux.append({
            "va": f"0x{w['va']:08X}",
            "base": f"0x{w['base']:08X}",
            "offset": f"0x{off:03X}",
            "kind": kind,
            "index": "" if pad is None else pad,
            "value": "unknown" if w["value"] is None else f"0x{w['value']:08X}",
        })
    print(f"[*] IOMUXC writes: {len(iomux)}")

    # GPIO defaults
    gpio = []
    for w in writes:
        if w["base"] in (0x53FCC000, 0x53FD0000, 0x53FA4000):
            reg = {0: "DR", 4: "GDIR", 8: "PSR", 0xC: "ICR1",
                   0x10: "ICR2", 0x14: "IMR", 0x18: "ISR"}.get(
                       w["offset"], f"+0x{w['offset']:X}")
            gpio.append({
                "bank": {0x53FCC000: "GPIO1", 0x53FD0000: "GPIO2",
                         0x53FA4000: "GPIO3"}[w["base"]],
                "reg": reg,
                "offset": f"0x{w['offset']:02X}",
                "value": "unknown" if w["value"] is None else f"0x{w['value']:08X}",
                "va": f"0x{w['va']:08X}",
            })
    print(f"[*] GPIO writes: {len(gpio)}")

    write_csv(args.out / "oemaddresstable.csv",
              [{"va": f"0x{va:08X}", "pa": f"0x{pa:08X}", "mb": mb}
               for va, pa, mb in oem],
              ["va", "pa", "mb"])
    write_csv(args.out / "iomuxc.csv", iomux,
              ["va", "base", "offset", "kind", "index", "value"])

    # Expand the packed IOMUXC registers into per-pad rows.
    # i.MX31 packs 4 mux fields (8 bits each) and 3 pad fields (10 bits
    # each) per 32-bit register.
    pins = []
    for r in iomux:
        idx = int(r["index"]) if r["index"] != "" else None
        if idx is None:
            continue
        try:
            val = int(r["value"], 16)
        except ValueError:
            continue
        if r["kind"] == "mux":
            for lane in range(4):
                field = (val >> (8 * lane)) & 0xFF
                pad = idx * 4 + lane
                pins.append({
                    "pad": pad,
                    "name": pad_names.get(pad, ""),
                    "kind": "mux",
                    "register": r["offset"],
                    "lane": lane,
                    "field": f"0x{field:02X}",
                    "out_mode": (field >> 4) & 0x7,
                    "in_mode": field & 0xF,
                })
        elif r["kind"] == "pad":
            for lane in range(3):
                field = (val >> (10 * lane)) & 0x3FF
                pad = idx * 3 + lane
                pins.append({
                    "pad": pad,
                    "name": pad_names.get(pad, ""),
                    "kind": "pad",
                    "register": r["offset"],
                    "lane": lane,
                    "field": f"0x{field:03X}",
                    "pue_pke": (field >> 7) & 0x3,
                    "pus": (field >> 5) & 0x3,
                    "hys": (field >> 4) & 1,
                    "ode": (field >> 3) & 1,
                    "dse": (field >> 1) & 0x3,
                    "sre": field & 1,
                })
    write_csv(args.out / "iomuxc-pins.csv", pins,
              ["pad", "name", "kind", "register", "lane", "field",
               "out_mode", "in_mode", "pue_pke", "pus", "hys", "ode",
               "dse", "sre"])
    write_csv(args.out / "startup-writes.csv",
              [{"va": f"0x{w['va']:08X}", "base": f"0x{w['base']:08X}",
                "offset": f"0x{w['offset']:03X}",
                "value": "unknown" if w["value"] is None else f"0x{w['value']:08X}",
                "width": w["width"], "mnemonic": w["mnemonic"]}
               for w in writes if w["base"] != 0x43FAC000],
              ["va", "base", "offset", "value", "width", "mnemonic"])
    write_csv(args.out / "gpio-defaults.csv", gpio,
              ["bank", "reg", "offset", "value", "va"])

    # Emit a Rockbox-ready packed IOMUXC table.
    c_lines = [
        "/* Generated by src/tools/parse_nk_platform.py from nk.exe. */",
        "/* Do not edit by hand; regenerate from firmware/nk.bin. */",
        '#include "zune30-platform.h"',
        "",
        "const struct zune30_iomuxc_reg zune30_iomuxc_table[] INITDATA_ATTR =",
        "{",
    ]
    for r in iomux:
        if r["value"] == "unknown":
            continue
        c_lines.append(f'    {{ 0x{int(r["offset"], 16):03X}, {r["value"]} }},')
    c_lines += [
        "};",
        "",
        "const unsigned int zune30_iomuxc_table_count =",
        "    sizeof(zune30_iomuxc_table) / sizeof(zune30_iomuxc_table[0]);",
        "",
    ]
    (args.out / "iomuxc-zune30.c").write_text("\n".join(c_lines))

    print(f"[+] wrote CSVs and iomuxc-zune30.c to {args.out}")

    if args.json:
        summary = {
            "image_start": f"0x{image_start:08X}",
            "entry": f"0x{entry:08X}",
            "nk_load": f"0x{load:08X}",
            "nk_size": size,
            "oemaddresstable": [
                {"va": f"0x{va:08X}", "pa": f"0x{pa:08X}", "mb": mb}
                for va, pa, mb in oem],
            "iomuxc_writes": len(iomux),
            "gpio_writes": len(gpio),
            "startup_writes": len(writes),
        }
        print(json.dumps(summary, indent=2))

    return 0


if __name__ == "__main__":
    sys.exit(main())
