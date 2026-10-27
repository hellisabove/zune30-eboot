# Zune 30 ("Keel") Reverse Engineering & Rockbox Port Initiative

Reverse engineering documentation, firmware tools, bootloader patches, and standalone hardware drivers for porting **Rockbox** to the Microsoft Zune 30 (Freescale i.MX31 / ARM1136).

---

## Repository Structure

```
.
├── ZUNE30_HARDWARE_REVERSE_ENGINEERING.md  # Comprehensive hardware register & MMIO documentation
├── AGENTS.md                               # Target architecture & reverse engineering guidelines
├── drivers/
│   └── nor_flash/                          # Standalone Spansion/CFI NOR Flash driver
├── scripts/                                # Python reverse engineering & firmware tooling
│   ├── convert_wince.py                    # Windows CE B000FF .bin <-> flat binary unpacker
│   ├── flat2bin.py                         # Windows CE B000FF .bin container packager
│   ├── patch_eboot.py                      # Automated EBoot signature bypass patcher
│   ├── extract_wince_romfs.py              # Windows CE ROMFS & XPR/LZX decompressor
│   ├── wincedecompr.py                     # Pure-Python WinCE LZX/XPR decompression engine
│   └── verify_live_dump.py                 # Live NOR dump parity & HAB security analyzer
└── zuneslayer/                             # Kernel exploit & NOR flasher deployment template
    └── ZuneSD/zuneslayer_kernel/zune30/    # Zune 30 XNA launcher & native flasher app
```

---

## Key Achievements

1. **Hardware MMIO Mapping:** Fully documented physical addresses for i.MX31 (CCM, IOMUXC, ATA, IPU LCD, MC13783 Atlas PMIC).
2. **Signature Bypass Solved:** Reversed RSA signature verification in EBoot (`0x80024584`), created both full-reflash (`B`) and in-place (`BLGT`) patch options.
3. **Standalone Drivers:** Clean, freestanding C driver for WEIM CS0 NOR Flash ([`drivers/nor_flash/`](drivers/nor_flash/)).
4. **Automated Tooling:** End-to-end Python pipeline for unpacking, patching, repacking, and verifying Windows CE binaries.

---

## License

Documentation and custom code are released under the [MIT License](drivers/nor_flash/LICENSE).
This project is an independent open-source research initiative and is not affiliated with Microsoft or Freescale/NXP.
