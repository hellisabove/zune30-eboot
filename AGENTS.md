# Zune 30 ("Keel") Reverse Engineering Guidelines for Rockbox

## 1. Objective and target

Reverse engineer the Zune 30 bootloader, recovery/update path and Windows CE
5.0-class kernel to document hardware initialisation and write clean,
standalone C drivers for an open-source **Rockbox** port.

- **SoC:** Freescale i.MX31L (ARM1136JF-S, ARMv6, little-endian, ARM +
  Thumb-1).
- **PMIC:** Freescale MC13783 "Atlas" (power, RTC, ADC, audio companion) on
  the CSPI controller at `0x50010000`.
- **Audio codec:** Wolfson WM8978 (SSI/I2S data; control bus unresolved —
  CSPI vs I2C).
- **Storage:** 1.8" PATA/ZIF HDD via the i.MX31 ATA controller, plus 2 MiB
  16-bit NOR flash for boot/recovery.
- **Display:** 240x320 portrait QVGA, 16 bpp RGB565, i.MX31 IPU SDC.
- **USB target:** Rockbox **mass storage (UMS)**, not MTP. MTP is out of
  scope.

## 2. Current project state and document map

Start with [README.md](README.md) and [docs/README.md](docs/README.md).

| Document | Contents |
| :--- | :--- |
| [docs/status.md](docs/status.md) | Current state, blockers, decisions, risks. |
| [docs/hardware.md](docs/hardware.md) | Board, boot chain, memory map, function catalog, PMIC. |
| [docs/boot-security.md](docs/boot-security.md) | HAB/MinCrypt, patch bytes, SCC alarm, flashing, recovery. |
| [docs/nor-layout.md](docs/nor-layout.md) | NOR map, `BOOT_CFG`, flat vs B000FF, update/HALT. |
| [docs/platform-tier0.md](docs/platform-tier0.md) | OEMAddressTable, CCM, ESDCTL, GPIO, IOMUXC, AVIC. |
| [docs/nk-os.md](docs/nk-os.md) | `nk.bin`, CE version, Pyxis shell, logging APIs. |
| [docs/rockbox-driver-plan.md](docs/rockbox-driver-plan.md) | Official driver inventory and porting order. |
| [docs/device-testing.md](docs/device-testing.md) | Build/deploy the CE helper and run read-only tests. |
| [docs/linux-build.md](docs/linux-build.md) | Linux build/deploy with CeGCC, csc and zune-deploy. |
| [src/drivers/nor_flash/README.md](src/drivers/nor_flash/README.md) | CFI NOR driver API, evidence and safety. |
| [zune-eboot.pages.dev](https://zune-eboot.pages.dev/) | External source-level reconstruction of nine EBOOT builds, including pyxis 2.3 / 3.30. |

Do not duplicate large register tables. Update the canonical document and
link to it.

## 3. Exact memory map

The kernel's own OEMAddressTable is authoritative:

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

For most blocks, uncached VA = cached VA + `0x20000000`. The derived table is
in [platform-tier0.md](docs/platform-tier0.md).

## 4. Peripheral base addresses

Use the Rockbox i.MX31 map; older notes in this repository had several
instances wrong.

### AIPS1 (`0x43F00000`)

| Block | Base |
| :--- | ---: |
| I2C1 | `0x43F80000` |
| I2C3 | `0x43F84000` |
| USB OTG | `0x43F88000` |
| ATA | `0x43F8C000` |
| UART1 | `0x43F90000` |
| UART2 | `0x43F94000` |
| I2C2 | `0x43F98000` |
| OWIRE | `0x43F9C000` |
| SSI1 | `0x43FA0000` |
| CSPI1 | `0x43FA4000` |
| KPP | `0x43FA8000` |
| IOMUXC | `0x43FAC000` |
| UART4 | `0x43FB0000` |
| UART5 | `0x43FB4000` |

### SPBA (`0x50000000`)

| Block | Base |
| :--- | ---: |
| SDHC1 | `0x50004000` |
| SDHC2 | `0x50008000` |
| UART3 | `0x5000C000` |
| CSPI2 | `0x50010000` |
| SSI2 | `0x50014000` |
| IIM | `0x5001C000` |
| ATA DMA/FIFO | `0x50020000` |
| SPBA control | `0x5003C000` |

### AIPS2 (`0x53F00000`)

| Block | Base |
| :--- | ---: |
| CCM | `0x53F80000` |
| CSPI3 | `0x53F84000` |
| GPT1 | `0x53F90000` |
| EPIT1 | `0x53F94000` |
| EPIT2 | `0x53F98000` |
| GPIO3 | `0x53FA4000` |
| SCC | `0x53FAC000` |
| IPU | `0x53FC0000` |
| GPIO1 | `0x53FCC000` |
| GPIO2 | `0x53FD0000` |
| SDMA | `0x53FD4000` |
| WDOG | `0x53FDC000` |

Other:

- AVIC `0x68000000`
- SDRAM `0x80000000`
- NOR CS0 `0xA0000000`
- ESDCTL `0xB8001000`
- WEIM `0xB8002000`

## 5. Boot chain and security model

The Zune 30 boots **externally from NOR CS0**. The ARM core fetches the
first instruction at `0xA0000000`; the i.MX31 internal boot ROM does not load
or authenticate EBoot on this path.

```text
reset -> NOR 0xA0000000 -> EBoot_StartUp -> CCM/SDRAM/MMU
      -> BootloaderMain -> OEMPlatformInit -> OEMPreDownload
      -> MinCrypt verify next image -> LaunchImage or halt 0xFFFFFFF3
```

Key facts:

- HAB is an internal-boot-ROM feature and is not the gate here. EBoot has no
  IVT/CSF. NXP states HAB secure boot is not supported on i.MX27/i.MX31.
- Microsoft **MinCrypt** (RSA-1024/SHA-1) is the signature gate inside
  EBoot (`FUN_88064584`).
- EBoot does not verify itself. It verifies the OS image and any update
  image before flashing.
- The two bypasses are file `0x249DC` and `0x25264`:
  `01 00 00 1A` (`bne`) -> `01 00 00 EA` (`b`).
- The NOR EBoot is a **flat 256 KiB XIP image** starting with `0xEA0007FE`.
  `B000FF` is only the stock updater container. Do not write B000FF at NOR
  offset 0.
- `BOOT_CFG` is 352 bytes at flash offset `0x40000` (PA `0xA0040000`),
  unauthenticated. It selects boot source/debug UART. The 64 KiB blocks at
  `0x50000/0x60000/0x70000` are the DRM area; recovery/NK is at `0x80000`.
- The first patched EBoot needs a direct programmer/clip, JTAG **only if the
  SJC fuses allow it**, or the SDRAM exploit. The stock updater rejects it.
- JTAG is not guaranteed. The i.MX31 SJC mode is fuse-controlled
  (`JTAG enabled`, `Secure JTAG`, `No Debug`, or `SJC_DISABLE`).
- A live NOR dump is required before trusting build-specific patch offsets.

See [boot-security.md](docs/boot-security.md) for the full
analysis.

## 6. Address translation rules

### EBoot

`EBoot-flat.bin` is linked at **VA `0x88040000`**:

```text
file offset = VA - 0x88040000
VA          = file offset + 0x88040000
PA (SDRAM)  = file offset + 0x80040000
PA (XIP)    = file offset + 0xA0000000
```

The reset branch is `0xEA0007FE` (`b +0x2000`), and the `ECEC` ROM header is
at file `0x40`.

### NK

`nk.bin` loads at **VA `0x88200000`**; startup is at `0x88201000`. The
container is `B000FF`, the flat image starts with `0xEA0003FE`
(`b +0x1000`).

### Windows CE virtual addresses

- Early boot accesses physical addresses directly.
- Post-MMU code uses the OEMAddressTable or `OALPAtoVA()`/`MmMapIoSpace()`.
- Cached VAs are in `0x80000000..0x9FFFFFFF`; uncached = cached +
  `0x20000000`.
- Do not use the old `0x8000xxxx` EBoot convention. Those are neither the
  linked VA nor the physical address; they are `file offset + 0x80000000`.

## 7. Reverse-engineering workflow

### Phase 1: bootloader triage

1. Confirm the reset vector and image base. For EBoot use `0x88040000`.
2. Extract the OEMAddressTable and the exact CCM/ESDCTL/WEIM sequence.
3. Harvest debug strings (`ERROR:`, `INFO:`, `OEM`, `EBOOT`, `ATA`, `PMIC`,
   `I2C`) and use xrefs to rename the output/verify functions.
4. Trace the MinCrypt verifier and both call-site branches.

### Phase 2: kernel and platform

1. Extract the NK image with `src/tools/extract_nk.py`.
2. Parse the OEMAddressTable, startup writes, IOMUXC and GPIO from `nk.exe`
   with `src/tools/parse_nk_platform.py`.
3. Compare the kernel values with EBoot; note order and differences.
4. Inspect the official driver modules for the next subsystem.

### Phase 3: Rockbox

1. Validate the Tier-0 target on hardware (UART1, IOMUXC/GPIO readback,
   GPT tick, watchdog).
2. Add Tier-1 drivers one at a time: PMIC, display/backlight, ATA, audio,
   keypad, battery.
3. Add UMS USB, then optional FM/TV-out/Wi-Fi.
4. Keep UMS, not MTP.

## 8. Rockbox subsystem extraction checklist

Use `target/arm/imx31/gigabeat-s/` as the architectural baseline, but verify
every Zune-specific value.

- **IOMUX/GPIO:** decode the packed IOMUXC writes from
  `src/platform/zune30/iomuxc.csv`; apply the GPIO defaults from
  `gpio-defaults.csv`.
- **MC13783 PMIC:** 32-bit SPI frame:
  bit 31 R/W, bits 30:25 register, bit 24 reserved, bits 23:0 data. The
  controller base is `0x50010000` (CSPI2 on the Rockbox map), but the pin
  group is named `CSPI3_*`; verify the instance/pin mapping.
- **LCD/backlight:** IPU SDC/DI timing, panel init, PMIC `LED_CONTROL_0..5`,
  GPIO3_12.
- **ATA/HDD:** power GPIO3_5, reset GPIO2_16, PMIC rails, ATA timing at
  `0x43F8C000`.
- **Audio:** WM8978 register init, SSI/I2S/AUDMUX, SDMA, headphone detect,
  PMIC anti-pop/routing. The control bus is unresolved (CSPI vs I2C).
- **USB:** OTG `0x43F88000`, PHY/VBUS/ID, DMA. Target UMS.

## 9. GhidraMCP rules

1. **Use address-based tools by default.**
   - Prefer `decompile_function_by_address(address="0x...")` over name-based
     calls when you have an address.
   - Prefer `rename_function_by_address(function_address="0x...", ...)`.
   - Pass hex addresses in `"0x88040000"` format.
2. **Paginate lists strictly.**
   - Never dump `list_methods`/`list_functions`/`list_strings`/
     `list_data_items` without small `offset` and `limit`.
   - Prefer `search_functions_by_name`.
3. **Pair decompile with disassembly.**
   - ARM coprocessor/MMU/cache code and tight hardware polling loops often
     need `disassemble_function(address="0x...")` alongside the decompiler.
4. **Commit findings back to Ghidra immediately.**
   - Rename functions with `oem_`/`oal_` for WinCE OAL routines,
     `<subsystem>_<action>` for hardware drivers, and `maybe_<name>` below
     80% confidence.
   - Rename variables (`param_1`, `uVar2`) to meaningful names.
   - Add decompiler comments on key MMIO lines with the physical register
     name and decoded fields.
5. **Preserve dual addresses.**
   - In reports and code comments, cite both VA and PA, for example:
     `/* Reversed from EBOOT @ VA 0x880649DC (XIP PA 0xA00249DC) */`.

## 10. Device testing and safety

- Keep the first run read-only: `DUMP_ONLY=1`, `ALLOW_FLASH=0`.
- Do not rely on `MessageBox`; the Pyxis shell may hide it or block. The file
  log and XNA Trace are the evidence.
- The upstream Zune 30 `zuneslayer` template does not launch
  `nativeapp.exe`; this checkout adds a best-effort `CreateProcess` path.
  Verify the XNA Trace before assuming the helper ran.
- Keep a full 2 MiB NOR dump and SHA-256. A dump alone is not a recovery
  method.
- Have a direct TSOP-48 programmer/clip, or JTAG only if the SJC fuses are
  verified.
- Never erase/program NOR while executing from NOR.
- Do not write a B000FF container at NOR offset 0.
- The helper's flash path refuses a payload that differs from the live EBoot
  outside the two patch sites.
- WiFi exfiltration is optional and opt-in. The Zune 30 has 802.11b/g; the
  helper can send dumps to `src/tools/wifi_receive.py` over TCP using
  `ws2.dll`. The Zune must already be associated; fall back to file logging.
- USB target remains UMS, not MTP.

## 11. Known unresolved items

- Exact PLL/IPG decode from the CCM raw values.
- Full Toshiba panel timing and power sequence.
- WM8978 control bus (CSPI vs I2C) and PMIC audio routing.
- Full Atlas regulator/charger/RTC/ADC sequence.
- Zune Pad/touch sensor path.
- CSPI instance/pin naming (`0x50010000` vs `CSPI3_*`).
- Exact NOR part marking and WP# strap.
- JTAG/SJC fuse state on retail units.
- Recovery image contents (not present in this checkout).
- Live NOR dump and build-specific patch offsets.
- Whether the Zune network stack allows a native helper socket after the
  kernel exploit; if not, `ndisuio.dll` raw frames are the fallback.

## 12. Documentation conventions

- Put a short **Status** and **Read with** block at the top of each document.
- Keep one canonical table per topic; link instead of copying.
- Mark provenance (live dump vs update package vs static analysis).
- Use explanatory function names, not raw `FUN_` names, in prose.
- Preserve both VA and PA when citing code or registers.
- Update [status.md](docs/status.md) when a blocker or decision
  changes.
