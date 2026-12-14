# Zune 30 hardware and boot chain

This document describes the Zune 30 ("Keel") board, its i.MX31 boot path, the
Windows CE memory map, and the hardware blocks that matter for a Rockbox
port.

> **Status:** static reverse engineering, cross-checked between EBoot and
> `nk.exe`. No hardware write path has been validated in this repository.
>
> **Read with:** [Tier 0 platform](platform-tier0.md) for the exact
> register tables, [boot security](boot-security.md) for the
> MinCrypt verdict and flashing, and
> [NK contents](nk-os.md) for the OS side.

## 1. Provenance

| Item | Value |
| :--- | :--- |
| Bootloader image | `firmware/EBoot-flat.bin` |
| EBoot SHA-256 | `dc92d013187e5e4108b7a1a10fa579069e8709f454fdba15bfab4c1297eecac8` |
| Kernel image | `firmware/nk.bin` |
| EBoot linked base | `0x88040000` |
| Analysis tools | REA/Ghidra, headerless raw ARM import |
| Hardware notes | board/teardown observations plus firmware evidence |

`EBoot-flat.bin` is reported to be an update-package/CAB payload, not a live
NOR dump. The live dump is the ground truth for build-specific offsets.
The separate recovery image mentioned in older notes is not present in this
checkout, so no claim about its contents is made here.

## 2. Board components

| Block | Device / interface | Evidence and caveats |
| :--- | :--- | :--- |
| SoC | Freescale i.MX31L (ARM1136JF-S, ARMv6, little-endian) | Part marking reported as `SCIMX31LVKM5`; firmware confirms i.MX31. |
| PMIC / companion | Freescale MC13783 "Atlas" | Controller base `0x50010000`; see the CSPI naming caveat below. |
| RAM | 64 MiB mobile SDRAM | Reported Samsung `K4M51323PC-DG75`, 32-bit bus. |
| NOR | 2 MiB, 16-bit, AMD/Spansion-compatible boot-sector flash | CFI geometry confirmed from EBoot; exact part marking **not** confirmed. |
| Storage | 1.8" PATA/ZIF HDD | Reported 30 GB Toshiba `MK3008GAL`; i.MX31 ATA controller at `0x43F8C000`. |
| Display | 240x320 portrait QVGA, 16 bpp RGB565 | i.MX31 IPU SDC at `0x53FC0000`; framebuffer at `0x80100000`. |
| Audio codec | Wolfson WM8978 | SSI/I2S data path; control bus is an open question (CSPI vs I2C). |
| Video out | Focus Enhancements `FS456LF` (reported) | Optional; `imx_xvc.dll` and TV-out registry entries. |
| Wi-Fi | 802.11b/g SDIO sub-module (reported) | `ks7010sd.dll`; optional for Rockbox. |

### CSPI naming caveat

The Rockbox i.MX31 map defines:

| Instance | Base |
| :--- | ---: |
| CSPI1 | `0x43FA4000` |
| CSPI2 | `0x50010000` |
| CSPI3 | `0x53F84000` |

EBoot drives the Atlas PMIC through **`0x50010000`**, so the controller is
CSPI2 on this map. However, the IOMUXC pin group used for the PMIC is named
`CSPI3_*` in the U-Boot/Rockbox pin list. The base address is hard evidence;
the instance/pin naming should be checked against the schematic before the
Rockbox PMIC driver is finalised.

## 3. Boot chain

```mermaid
graph TD
    Reset["Reset: fetch from NOR CS0 at 0xA0000000"] --> StartUp["eboot_StartUp (VA 0x88042000)"]
    StartUp --> Clocks["CCM PLLs + ESDCTL SDRAM init"]
    Clocks --> MMU["MMU / OEMAddressTable"]
    MMU --> BootMain["eboot_BootloaderMain (VA 0x88065348)"]
    BootMain --> Debug["OEMDebugInit (VA 0x880677AC)"]
    BootMain --> Platform["OEMPlatformInit (VA 0x88064008)"]
    Platform --> PMIC["pmic_atlas_init (VA 0x8805BEAC)"]
    Platform --> LCD["ipu_lcd_init (VA 0x8805B720)"]
    Platform --> ATA["ata_hdd_init (VA 0x88063920)"]
    Platform --> Keys["keypad_init (VA 0x8805BD18)"]
    BootMain --> PreDownload["OEMPreDownload (VA 0x880649FC)"]
    PreDownload --> Verify["eboot_verify_signature (VA 0x88064584)"]
    Verify -->|"valid MinCrypt"| Launch["eboot_LaunchImage (VA 0x88042BA0)"]
    Verify -->|"invalid / unsigned"| Halt["halt 0xFFFFFFF3"]
```

Important properties:

* EBoot is the first stage. The i.MX31 boot ROM does **not** load or verify it
  on the external-NOR path.
* EBoot copies itself to SDRAM at physical `0x80040000` (VA `0x88040000`)
  before doing much work.
* EBoot verifies the **next** image (the OS it launches, or an update it is
  about to flash) with Microsoft MinCrypt, not HAB.
* The full security analysis and patch bytes are in
  [boot-security.md](boot-security.md).

## 4. Address model

`EBoot-flat.bin` is linked at **VA `0x88040000`**:

```text
file offset = VA - 0x88040000
VA          = file offset + 0x88040000
PA (SDRAM)  = file offset + 0x80040000
PA (XIP)    = file offset + 0xA0000000
```

Proof:

* ROM header at file `0x40`: `pTOC = 0x8806FBC4`; file offset `0x2FBC4`
  contains the matching ROMHDR (`physfirst = 0x88040000`).
* Internal string pointers are `0x8804xxxx`; for example `0x880498B0` points
  at `"DisplaySplashScreen: bitmap format not supported."` at file `0x98B0`.
* OEMAddressTable maps `VA 0x88000000 -> PA 0x80000000`, 64 MiB.

Older notes used `0x8000xxxx` addresses. Those are only
`file offset + 0x80000000`, not a real VA or PA. Add `0x08040000` to convert
them to the linked VA.

### Exact OEMAddressTable

From `nk.exe`; the EBoot table matches:

```text
VA          PA          Size
0x88000000  0x80000000  64 MB   SDRAM CSD0
0x80000000  0xA0000000  64 MB   NOR CS0
0x90000000  0xB4000000  32 MB   CS4
0x97000000  0x68000000   1 MB   AVIC
0x97200000  0xB8000000   1 MB   M3IF / EMI
0x97300000  0xB8002000   1 MB   WEIM
0x97400000  0xB8003000   1 MB   NFC
0x97500000  0xB8001000   1 MB   ESDCTL
0x97600000  0x30000000   1 MB   L2CC
0x97700000  0x1FFFC000   1 MB   internal SRAM
0x98000000  0x40000000  64 MB   AIPS1
0x9C000000  0x50000000  64 MB   SPBA + AIPS2 window
```

For most blocks, uncached VA = cached VA + `0x20000000`. The exact derived
table for CCM, IPU, GPIO, IIM, ATA, UART, USB, AVIC, ESDCTL, WEIM and NOR is
in [platform-tier0.md](platform-tier0.md).

## 5. Bootloader function catalog

Names are descriptive (the image is stripped), not original Microsoft
symbols. All addresses are VAs in the linked EBoot image.

| Function | VA | Role |
| :--- | ---: | :--- |
| `eboot_StartUp` | `0x88042000` | Reset handler: masks interrupts, initialises CCM PLLs, SDRAM and MMU. |
| `eboot_BootloaderMain` | `0x88065348` | Main C entry: debug init, platform init, predownload/launch. |
| `OEMDebugInit` | `0x880677AC` | UART1 pads/clocks and debug output. |
| `EdbgOutputDebugString` | `0x88063AB4` | Formatted bootloader debug output. |
| `OEMWriteDebugByte` | `0x88067A0C` | Raw UART1 transmit (`UTXD` at `0x43F90040`). |
| `OEMPlatformInit` | `0x88064008` | Hardware bring-up dispatcher (PMIC, LCD, HDD, keypad). |
| `pmic_atlas_init` | `0x8805BEAC` | MC13783 regulator/ADC/charger setup over CSPI. |
| `mc13783_spi_xfer` | `0x8805D644` | 32-bit Atlas SPI frame transfer. |
| `ipu_lcd_init` | `0x8805B720` | IPU DI/SDC, 240x320 16 bpp, framebuffer at `0x80100000`. |
| `backlight_init` | `0x8806602C` | Backlight PDD structures. |
| `backlight_set_brightness` | `0x880660D4` | PMIC LED/backlight level (boot default `0x43`). |
| `ata_hdd_init` | `0x88063920` | HDD power/reset and ATA controller init. |
| `ata_set_timings` | `0x8805AD58` | ATA PIO timing registers at `0x43F8C000`. |
| `keypad_init` / `kpp_keypad_init` | `0x8805BD18` / `0x8805BAE4` | KPP matrix scan setup at `0x43FA8000`. |
| `eboot_verify_signature` | `0x88064584` | MinCrypt verifier for the next image. |
| `eboot_LaunchImage` | `0x88042BA0` | Cache/TLB/MMU teardown and branch to the kernel. |

## 6. Clocks, IOMUX and GPIO

The exact startup values are in
[platform-tier0.md](platform-tier0.md). The important
correction is that older notes mixed the CCM register offsets and the
CGR0/CGR1/CGR2 values.

### CCM (`0x53F80000`)

| Offset | Register | Value |
| ---: | :--- | ---: |
| `0x00` | CCMR | `0x1D270E6C` |
| `0x04` | PDR0 | `0xFF841E5B` |
| `0x08` | PDR1 | not written |
| `0x0C` | RCSR | read; if bit 4 is clear, set it (`FPM_EN`) |
| `0x10` | MPCTL | `0x00082407` |
| `0x14` | UPCTL | `0x007C1822` |
| `0x18` | SPCTL | `0x00021C01` |
| `0x1C` | COSR | `0x00000286`, later `0x00000086` |
| `0x20` | CGR0 | `0x0030FCC0` |
| `0x24` | CGR1 | `0xC0C00C00` |
| `0x28` | CGR2 | `0xFFFFC300` |
| `0x60` | PMCR1 | read-modify: `(old & ~0x1E00) \| 0x1800` |

The raw values are exact; the PLL/divider decode and the resulting IPG clock
still need hardware validation.

### IOMUXC (`0x43FAC000`)

`nk.exe` writes 195 IOMUXC registers, including late writes at `0x224` and
`0x2F8`. The sequence starts at `0x88201244` and ends at `0x882018AC`.

* `IOMUXC + 0x08 = 0x04000228` (GPR)
* `SW_MUX_CTL`: `0x00C..0x150`, 4 pins per word, 8 bits per pin
* `SW_PAD_CTL`: `0x154..0x308`, 3 pins per word, 10 bits per pin

The raw table is `src/platform/zune30/iomuxc.csv`; the decoded per-pin view is
`src/platform/zune30/iomuxc-pins.csv`. Key groups include CSPI, USB OTG/host,
LCD data/sync, keypad matrix, UART1, SDHC and the external memory bus.

### GPIO defaults

| Bank | GDIR | DR |
| :--- | ---: | ---: |
| GPIO1 | `0x65600001` | `0x61600000` |
| GPIO2 | `0x00011200` | `0x00010000` |
| GPIO3 | `0x03F1F0EB` -> later `0x03F170EF` | `0x03210008` |

A later read-modify-write clears GPIO1 bit 24.

## 7. MC13783 Atlas PMIC

The PMIC uses the controller at `0x50010000`. Frames are 32 bits:

```text
bit 31      R/W (1 = write, 0 = read)
bits 30:25  6-bit register address
bit 24      reserved
bits 23:0   24-bit data
```

Decoded packets observed in `pmic_atlas_init`:

| Reg | Name | Data | Frame | Purpose |
| ---: | :--- | ---: | ---: | :--- |
| `0x01` | `INTERRUPT_MASK_0` | `0x00FEDFFF` | `0x82FEDFFF` | Mask primary interrupts |
| `0x04` | `INTERRUPT_MASK_1` | `0x00FFEFC7` | `0x88FFEFC7` | Mask secondary/charger interrupts |
| `0x0D` | `POWER_CTL0` | `0x00000000` | `0x9A000000` | Sleep/watchdog timers |
| `0x0F` | `POWER_CTL2` | `0x00000020` | `0x9E000020` | WDI reset configuration |
| `0x18` | `MEMORY_A` | `0x00004410` | `0xB0004410` | Buck switching configuration |
| `0x1A` | `REGULATOR_MODE_0` | `0x00024024` | `0xB4024024` | `SW1A/B` core, `SW2A/B` memory/IO |
| `0x1B` | `REGULATOR_MODE_1` | `0x0000C00C` | `0xB600C00C` | `SW3` and boost |
| `0x1C` | `POWER_MISC` | `0x00223A8E` | `0xB8223A8E` | Audio ground gating |
| `0x1D` | `REGULATOR_MODE_2` | `0x0022020E` | `0xBA22020E` | `VIOHI`, `VIOLO`, `VAUDIO` |
| `0x1E` | `REGULATOR_MODE_3` | `0x000606EC` | `0xBC0606EC` | `VMMC1`, `VMMC2`, `VUSB`, `VUSB2` |
| `0x20` | `ADC_0` | `0x0000FFF8` | `0xC000FFF8` | Battery ADC |
| `0x21` | `ADC_1` | `0x000001C0` | `0xC20001C0` | Charger thresholds |
| `0x2B` | `CHARGER_0` | `0x00000008` | `0xD6000008` | Trickle charging |
| `0x33` | `LED_CONTROL_0` | `0x00006400` | `0xE6006400` | Backlight LED current |

Power groups:

* **HDD:** `VMMC1` (3.3 V), `VIOLO` (1.8 V), GPIO3_5 (spindle gate),
  GPIO2_16 (ATA reset).
* **LCD:** `VIOHI` (2.8 V), GPIO3_12 (panel reset), `LED_CONTROL_0`
  (backlight).
* **USB:** `VUSB` (3.3 V), `VUSB2` (2.775 V PHY), `CHARGER_0` (VBUS sense).

The full regulator/charger/RTC/ADC sequence still needs to be reversed from
`pmicPdk_atlas.dll` and `pmicSdk_atlas.dll`.

## 8. Storage, display, audio, USB, wireless

### HDD / ATA

* i.MX31 ATA controller: `0x43F8C000`.
* Power: PMIC `VMMC1`/`VIOLO` plus GPIO3_5.
* Reset: GPIO2_16, active low.
* EBoot sets PIO timing in `ata_set_timings`; the OS driver adds its own
  registry timing and DMA policy. The closest Rockbox baseline is the
  Gigabeat S `ata-imx31.c`.

### NOR

* 2 MiB, 16-bit, CFI AMD/Spansion-compatible.
* EBoot at offset `0x000000`, 256 KiB. Code ends at `0x2FB04`; content ends
  at `0x30FD0`; signature block 2 is at `0x3F000`; block 1 is at `0x1000`.
* `BOOT_CFG` at `0x040000` (`0xA0040000`): 352 bytes inside a 64 KiB erase
  block. It is unauthenticated and selects the boot source, debug UART and
  KITL settings.
* Three unnamed 64 KiB blocks at `0x050000`, `0x060000`, `0x070000`
  (the DRM area).
* Recovery/NK region at `0x080000` (`0xA0080000`), 1.5 MiB.
* EBoot is a flat XIP image; see the container note below.

### Display / backlight

* IPU SDC at `0x53FC0000`.
* 240x320 portrait, 16 bpp RGB565, framebuffer at `0x80100000`.
* Panel reset GPIO3_12; backlight via Atlas `LED_CONTROL_0..5`.
* Full Toshiba panel timing is still in `ddraw_ipu_sdc.dll` / `ipu_base.dll`.

### Audio

* Wolfson WM8978.
* Data path is SSI/I2S through AUDMUX/SSI.
* Control bus is unresolved: the Rockbox Gigabeat S target uses I2C, while
  `wavedev_wm8978.dll` imports `CSPDDK.dll`, suggesting CSPI. Verify from the
  driver and board before writing the Rockbox codec driver.
* Headphone detect and PMIC anti-pop/routing still need reverse engineering.

### USB

* i.MX31 OTG base `0x43F88000`.
* Official stack: `usbfn.dll` (function) and `hcd_hsotg.dll` (host).
* Rockbox target: **USB mass storage (UMS)**, not MTP. Linux must see a
  normal disk for drag-and-drop.

### FM / TV-out / Wi-Fi

Optional and low priority:

* `FMTuner.dll` — CSPI/GPIO FM tuner.
* `imx_xvc.dll` / Focus FS456 — TV-out.
* `ks7010sd.dll` / SDHC — SDIO Wi-Fi.

## 9. Container formats: flat NOR image vs B000FF

This distinction is easy to get wrong:

| Item | Format | Notes |
| :--- | :--- | :--- |
| EBoot in NOR | raw 256 KiB XIP image | First word `0xEA0007FE`; executed at reset. |
| `EBoot-flat.bin` in this repo | raw flat image | Same bytes as the NOR image (for the analysed build). |
| Stock `EBoot.bin` update file | Windows CE `B000FF\n` container | Consumed by the stock updater, not written literally to offset 0. |
| `nk.bin` | `B000FF\n` container | Contains the kernel/ROM filesystem; flashed into the NK region. |

A `B000FF` file has a 15-byte header (`B000FF\n`, image start, image length),
chunk records with `address/length/checksum/data`, and a termination record
whose length field is the entry point. The direct helper never writes that
container to NOR.

## 10. Open questions

1. Exact PLL frequencies and IPG/HCLK from the raw CCM values.
2. Full Toshiba panel timing and panel power sequence.
3. WM8978 control bus (CSPI vs I2C) and PMIC audio routing.
4. Full Atlas regulator/charger/RTC/ADC sequence.
5. Zune Pad / touch sensor path (KPP matrix vs ADC/GPIO).
6. Exact NOR part marking and WP# strap.
7. CSPI instance/pin naming (base `0x50010000` vs `CSPI3_*` pin group).
8. JTAG/SJC fuse state on retail units.
9. Whether the bootloader leaves CCM/ESDCTL in a state Rockbox can inherit.
10. Recovery image contents (not present in this checkout).

## 11. References

* [platform-tier0.md](platform-tier0.md) — exact register
  tables and derived VAs.
* [boot-security.md](boot-security.md) — HAB/MinCrypt,
  patch sites and flashing.
* [nk-os.md](nk-os.md) — OS, shell and logging.
* [rockbox-driver-plan.md](rockbox-driver-plan.md) — driver
  inventory and priorities.
* NXP white paper, *Security Features in the i.MX31 and i.MX31L Multimedia
  Applications Processors* (external boot is a non-secure state).
* NXP AN4581 / AN4547 (HAB is not supported on i.MX27/i.MX31).
* Rockbox `firmware/export/imx31l.h` and the Gigabeat S target.
