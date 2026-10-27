# Zune 30 (Freescale i.MX31 / Windows CE) Reverse Engineering Report for Rockbox

## 1. Executive Summary & Hardware Target Specifications

This report documents the reverse engineering of the Microsoft Zune 30 ("Keel") bootloader ([`EBoot-flat.bin`](file:///home/nedi/zune-rockbox/firmware/EBoot-flat.bin)), Windows CE recovery image ([`recovery-flat.bin`](file:///home/nedi/zune-rockbox/firmware/recovery-flat.bin)), and hardware PCB layout ([`zune_top.jpg`](file:///home/nedi/zune-rockbox/zune_top.jpg)) to support the native Rockbox open-source firmware port.

```mermaid
graph TD
    Reset["Reset Vector (0x00000000 / 0x80000000)"] -->|"b 0x80002000"| StartUp["eboot_StartUp (0x80002000)"]
    StartUp -->|"Init Clocks (CCM) & SDRAM (ESDCTL)"| MMUInit["ARMInit (0x80002ad8)"]
    MMUInit -->|"Map OEMAddressTable"| BootMain["eboot_BootloaderMain (0x80025348)"]
    BootMain --> OEMDebugInit["OEMDebugInit (0x800277ac)"]
    BootMain --> OEMPlatformInit["OEMPlatformInit (0x80024008)"]
    OEMPlatformInit --> PMICInit["pmic_atlas_init (0x8001beac) - CSPI3"]
    OEMPlatformInit --> LCDInit["ipu_lcd_init (0x8001b720) - 240x320 RGB565"]
    OEMPlatformInit --> ATAInit["ata_hdd_init (0x80023920) - PATA ZIF"]
    OEMPlatformInit --> KeyInit["keypad_init (0x8001bd18) - KPP Matrix"]
    BootMain --> OEMPreDownload["OEMPreDownload (0x800249fc)"]
    OEMPreDownload -->|"Finds nk.bin / recovery.bin"| VerifySig["eboot_verify_signature (0x80024584)"]
    VerifySig -->|"Valid MinCrypt RSA Signature"| Launch["eboot_LaunchImage (0x80002ba0)"]
    VerifySig -->|"Unsigned / Mismatched"| Halt["HALT (0xFFFFFFF3)"]
```

### Component Breakdown
- **SoC:** Freescale i.MX31L (`SCIMX31LVKM5`, ARM1136JF-S core, ARMv6, Little Endian).
- **PMIC & Audio Companion:** Freescale MC13783VK ("Atlas") connected via **CSPI3** (`0x50010000`).
- **RAM:** Samsung `K4M51323PC-DG75` 512 Mbit (64 MB) Mobile SDRAM (32-bit bus @ 133 MHz).
- **NOR Flash:** Spansion `224LA53B` / S29GL-series 16-bit Parallel NOR Flash (holding EBoot and manufacturing blocks).
- **Storage:** 1.8" 30GB Toshiba PATA/ZIF Hard Drive via i.MX31 internal ATA controller (`0x43F8C000`).
- **Display:** 240x320 portrait QVGA LCD, 16bpp RGB565, driven by i.MX31 IPU SDC (`0x53FC0000`).
- **Video / TV-Out:** Focus Enhancements `FS456LF` video encoder.
- **Wi-Fi:** 802.11b/g sub-module on bottom-left of motherboard.

---

## 2. Memory Map & Windows CE Address Translation

Physical-to-virtual memory mapping is defined by `OEMAddressTable` at `0x800029a4`:

| Virtual Address (VA) | Physical Address (PA) | Size (MB) | Hardware Block & Purpose |
| :--- | :--- | :--- | :--- |
| `0x88000000` | `0x80000000` | 64 MB | SDRAM Bank 0 (`CSD0`) - Main memory & Framebuffer (`0x80100000`) |
| `0x80000000` | `0xA0000000` | 64 MB | NOR Flash (`CS0`) - Bootloader & Recovery ROM |
| `0x90000000` | `0xB4000000` | 32 MB | CS4 / Expansion |
| `0x97000000` | `0x68000000` | 1 MB | AVIC (ARM Vectored Interrupt Controller) |
| `0x97200000` | `0xB8000000` | 1 MB | ESDCTL (SDRAM Controller) |
| `0x97300000` | `0xB8002000` | 1 MB | WEIM (Wireless External Interface Module / NOR Flash Controller) |
| `0x97700000` | `0x1FFFC000` | 1 MB | Internal SRAM (16 KB on-chip) |
| `0x98000000` | `0x40000000` | 64 MB | **AIPS1:** UART1 (`0x43F90000`), ATA (`0x43F8C000`), IOMUXC (`0x43FAC000`), USB (`0x43F88000`) |
| `0x9C000000` | `0x50000000` | 64 MB | **SPBA & AIPS2:** CSPI3 (`0x50010000`), CCM (`0x53F80000`), IPU (`0x53FC0000`), GPIO1–3 |

---

## 3. Bootloader Triage & Function Catalog (`EBoot-flat.bin`)

| Function Name | Address | Description |
| :--- | :--- | :--- |
| `eboot_StartUp` | `0x80002000` | Reset handler: masks interrupts, initializes CCM PLLs, SDRAM, and MMU. |
| `eboot_BootloaderMain` | `0x80025348` | Primary C entry point: dispatches debug init, platform init, and launch logic. |
| [`OEMDebugInit`](file:///home/nedi/zune-rockbox/firmware/EBoot-flat.bin#L1) | `0x800277ac` | Configures CCM clocks, IOMUX UART pads, GPIO1_22, and enables UART1 serial. |
| [`EdbgOutputDebugString`](file:///home/nedi/zune-rockbox/firmware/EBoot-flat.bin#L1) | `0x80023ab4` | Formats and outputs bootloader debug logs over serial (`%s`, `%d`, `%x`, CRLF). |
| [`OEMWriteDebugByte`](file:///home/nedi/zune-rockbox/firmware/EBoot-flat.bin#L1) | `0x80027a0c` | Transmits raw byte to UART1 `UTXD` (`0x43F90040`) after checking `UTS` `TXFULL`. |
| [`OEMPlatformInit`](file:///home/nedi/zune-rockbox/firmware/EBoot-flat.bin#L1) | `0x80024008` | Central hardware bring-up dispatcher (PMIC, LCD, Backlight, HDD, Keypad). |
| [`pmic_atlas_init`](file:///home/nedi/zune-rockbox/firmware/EBoot-flat.bin#L1) | `0x8001beac` | Programs MC13783 Atlas PMIC power rails, buck converters, and ADCs via CSPI3. |
| [`mc13783_spi_xfer`](file:///home/nedi/zune-rockbox/firmware/EBoot-flat.bin#L1) | `0x8001d644` | Full CSPI transfer routine: formats 32-bit frame, triggers exchange, polls `TC`. |
| [`ipu_lcd_init`](file:///home/nedi/zune-rockbox/firmware/EBoot-flat.bin#L1) | `0x8001b720` | Configures IPU DI/SDC, 240x320 16bpp framebuffer at `0x80100000`, GPIO3_12. |
| [`backlight_init`](file:///home/nedi/zune-rockbox/firmware/EBoot-flat.bin#L1) | `0x8002602c` | Initializes backlight PDD driver structures. |
| [`backlight_set_brightness`](file:///home/nedi/zune-rockbox/firmware/EBoot-flat.bin#L1) | `0x800260d4` | Sets LCD brightness level (default bootloader level `0x43`). |
| [`ata_hdd_init`](file:///home/nedi/zune-rockbox/firmware/EBoot-flat.bin#L1) | `0x80023920` | Power gates HDD via GPIO3_5, asserts GPIO2_16 reset, initializes controller. |
| [`ata_set_timings`](file:///home/nedi/zune-rockbox/firmware/EBoot-flat.bin#L1) | `0x8001ad58` | Sets hardware PIO timing cycles in i.MX31 ATA controller (`0x43F8C000`). |
| [`keypad_init`](file:///home/nedi/zune-rockbox/firmware/EBoot-flat.bin#L1) / [`kpp_keypad_init`](file:///home/nedi/zune-rockbox/firmware/EBoot-flat.bin#L1) | `0x8001bd18` / `0x8001bae4` | Configures KPP controller (`0x43FA8000`) for matrix button scan. |
| [`eboot_verify_signature`](file:///home/nedi/zune-rockbox/firmware/EBoot-flat.bin#L1) | `0x80024584` | Validates Microsoft MinCrypt SHA-1/RSA-1024 signature on ROM images. |
| [`eboot_LaunchImage`](file:///home/nedi/zune-rockbox/firmware/EBoot-flat.bin#L1) | `0x80002ba0` | Flushes caches, clears TLB, disables MMU (`0x878`), and branches to kernel. |

---

## 4. Clock (CCM) & IOMUX Pin Configuration

### Writes to `CCM_BASE` (`0x53F80000`)
- **`CCM_RCSR` (`0x53F8000C`):** `|= 0x10` (`FPM_EN` frequency pre-multiplier enabled).
- **`CCM_CGR0` (`0x53F80020`):** Default `0x0030FCC0`; `|= 0x3000` (ATA clock gate enabled).
- **`CCM_CGR1` (`0x53F80024`):** Default `0xFFFFC300`; `|= 0x300000` (KPP keypad clock), `|= 0xC00000` (IPU display clock).
- **`CCM_CGR2` (`0x53F80028`):** Default `0x00000286`; `|= 0x30` (CSPI3 PMIC clock gate enabled).
- **PLL Configuration (`eboot_StartUp` @ `0x80002168`):**
  - `CCM_CCMR` (`0x00`): `0x00021C01`
  - `CCM_PDR0` (`0x04`): `0x00082407`
  - `CCM_MPCTL` (`0x10`): `0x0000F0F0` (MCU PLL)
  - `CCM_UPCTL` (`0x14`): `0xFF841E5B` (USB 48MHz PLL)
  - `CCM_SRPCTL` (`0x18`): `0x007C1822` (Audio/Serial PLL)
  - `CCM_COSR` (`0x1C`): `0x1D270E6C`

### Pin Configuration Table (Zune 30 vs. Rockbox Gigabeat S)

```c
struct imx31_pin_config {
    const char *signal;
    uint32_t iomux_reg;       /* Physical address in IOMUXC (0x43FAC000) */
    uint32_t zune30_mux;      /* Zune 30 (Keel) configuration */
    uint32_t gigabeat_s_mux;  /* Gigabeat S (Rockbox target) configuration */
    const char *notes;
};

static const struct imx31_pin_config target_pinmux[] = {
    { "UART1_TXD",   0x43FAC0B8, 0x00000038, 0x00000000, "Debug UART TX (Zune: UART1 via IOMUX, Gig: UART1)" },
    { "UART1_RXD",   0x43FAC0B8, 0x00003800, 0x00000000, "Debug UART RX (Bitfield offset 8)" },
    { "CSPI3_MOSI",  0x43FAC048, 0x00000001, 0x00000001, "Atlas MC13783 PMIC SPI (Both use CSPI3 @ 0x50010000)" },
    { "ATA_PWR_EN",  0x53FA4000, GPIO_PIN(3, 5),  PMIC_REG,   "HDD Power: Zune uses GPIO3_5; Gigabeat uses PMIC rail" },
    { "ATA_RESET",   0x53FD0000, GPIO_PIN(2, 16), GPIO_PIN(2, 16), "HDD Reset: Active-low ATA reset on GPIO2_16" },
    { "LCD_PWR_EN",  0x53FA4000, GPIO_PIN(3, 12), GPIO_PIN(3, 12), "Display: Portrait 240x320 RGB565 @ 0x80100000" },
    { "KPP_MATRIX",  0x43FA8000, 0x00000407, 0x00000407, "Keypad: KPP controller for D-pad matrix scanning" },
    { "HOLD_SWITCH", 0x53FA4000, GPIO_PIN(3, 10), GPIO_PIN(3, 10), "Hold Switch: Read via GPIO3_DR bit 10/11" },
};
```

---

## 5. MC13783 Atlas PMIC Architecture & Decoded SPI Packets

The MC13783 PMIC communication uses CSPI3 (`0x50010000`). Frames are 32 bits:
- **Bit 31:** R/W flag (`1` = Write, `0` = Read)
- **Bits 30:25:** 6-bit register address (`0`–`63`)
- **Bits 23:0:** 24-bit payload data

### Decoded Bootloader Packets ([`pmic_atlas_init`](file:///home/nedi/zune-rockbox/firmware/EBoot-flat.bin#L1) @ `0x8001beac`)

| Reg | Register Name | 24-bit Data | 32-bit SPI Frame | Purpose |
| :--- | :--- | :--- | :--- | :--- |
| `0x01` | `INTERRUPT_MASK_0` | `0x00FEDFFF` | `0x82FEDFFF` | Mask unneeded primary interrupts |
| `0x04` | `INTERRUPT_MASK_1` | `0x00FFEFC7` | `0x88FFEFC7` | Mask secondary/charger interrupts |
| `0x0D` | `POWER_CTL0` | `0x00000000` | `0x9A000000` | Sleep / watchdog timers |
| `0x0F` | `POWER_CTL2` | `0x00000020` | `0x9E000020` | WDI reset configuration |
| `0x18` | `MEMORY_A` | `0x00004410` | `0xB0004410` | Buck converter switching configuration |
| `0x1A` | `REGULATOR_MODE_0` | `0x00024024` | `0xB4024024` | Enables `SW1A/B` (Core 1.2V) & `SW2A/B` (Mem/IO 1.8V) |
| `0x1B` | `REGULATOR_MODE_1` | `0x0000C00C` | `0xB600C00C` | Enables `SW3` & boost converter |
| `0x1C` | `POWER_MISC` | `0x00223A8E` | `0xB8223A8E` | Audio codec ground gating |
| `0x1D` | `REGULATOR_MODE_2` | `0x0022020E` | `0xBA22020E` | **LCD & I/O Rails:** `VIOHI` (2.8V), `VIOLO` (1.8V), `VAUDIO` |
| `0x1E` | `REGULATOR_MODE_3` | `0x000606EC` | `0xBC0606EC` | **HDD & USB Rails:** `VMMC1` (3.3V), `VMMC2` (3.0V), `VUSB`, `VUSB2` |
| `0x20` | `ADC_0` | `0x0000FFF8` | `0xC000FFF8` | Battery voltage (`BATT`) ADC conversion |
| `0x21` | `ADC_1` | `0x000001C0` | `0xC20001C0` | Charge comparator thresholds |
| `0x2B` | `CHARGER_0` | `0x00000008` | `0xD6000008` | Trickle charging enable |
| `0x33` | `LED_CONTROL_0` | `0x00006400` | `0xE6006400` | Backlight LED current regulation |
| `0x35` | `TRIM_0` | `0x00001E01` | `0xEA001E01` | Internal bandgap reference trim |

### Subsystem Voltage Power Control
- **HDD Power:** `VMMC1` (3.3V) + `VIOLO` (1.8V) + GPIO3_5 (P-FET spindle gate) + GPIO2_16 (ATA Reset).
- **LCD Power:** `VIOHI` (2.8V) + GPIO3_12 (Panel reset) + `LED_CONTROL_0` (PWM backlight).
- **USB Power:** `VUSB` (3.3V transceiver) + `VUSB2` (2.775V PHY) + `CHARGER_0` (VBUS sense).

---

## 6. Security, HAB, and NOR Flashing Assessment

1. **Hardware HAB is Bypassed:** i.MX31 pins are hard-strapped to direct NOR boot (`BOOT_MODE = 11`), bypassing internal ROM HAB. No Image Vector Table (IVT) or Command Sequence File (CSF) exists in [`EBoot.bin`](file:///home/nedi/Downloads/EBoot.bin).
2. **Software Signature Enforcement:** Stock EBoot strictly validates Microsoft MinCrypt SHA-1 / RSA-1024 signatures via [`eboot_verify_signature`](file:///home/nedi/zune-rockbox/firmware/EBoot-flat.bin#L1) (`0x80024584`). Unsigned images halt boot with `0xFFFFFFF3`.
3. **Built-in Self-Flashing Routine:** If a signed `.bin` file targeting Region 10 (`0x80000000` / `0xA0000000`) is placed on the drive, EBoot will erase and flash NOR Flash sector 0 via `FUN_80024e84` and `FUN_800261cc`.
4. **Recovery Driver Audit:** [`recovery-flat.bin`](file:///home/nedi/zune-rockbox/firmware/recovery-flat.bin) contains **no** NOR stream drivers (`FLASH.DLL` / `FMD_*`). NOR Flash is unmounted in userland CE.
5. **JTAG & Flashing:** JTAG access directly to the WEIM bus (`0xA0000000`) allows full reprogramming of NOR flash sector 0. SCC Secure RAM zeroing does not impact NOR Flash or Rockbox execution.

---

## 7. Windows CE B000FF .bin Container Format & EBoot Patching

### Binary Container Structure
A Windows CE `.bin` file (`B000FF\n`) consists of a 15-byte file header followed by chunked data records and a 12-byte termination record:

```
[0x00..0x06] Magic Signature:   "B000FF\n" (7 bytes)
[0x07..0x0A] ImageStart:        uint32 LE (e.g., 0x80000000)
[0x0B..0x0E] ImageLength:       uint32 LE (e.g., 0x00040000 = 256 KB)

Records (repeat):
  [+0x00..+0x03] RecordAddress:  uint32 LE (Target RAM/Flash base address)
  [+0x04..+0x07] RecordLength:   uint32 LE (Size of chunk in bytes)
  [+0x08..+0x0B] RecordChecksum: uint32 LE (sum(RecordData) & 0xFFFFFFFF)
  [+0x0C..+end]  RecordData:     raw bytes of length RecordLength

Termination Record:
  [+0x00..+0x03] RecordAddress:  0x00000000
  [+0x04..+0x07] RecordLength:   EntryPoint address (e.g., 0x80002000)
  [+0x08..+0x0B] RecordChecksum: 0x00000000
```

### Signature Enforcement Bypass Patches
In [`firmware/EBoot-flat.bin`](file:///home/nedi/zune-rockbox/firmware/EBoot-flat.bin):
- **Boot Check Bypass:** Offset `0x0249DC` (`0x800249DC`) — change `0x1A000001` (`bne 0x800249E8`) to `0xEA000001` (`b 0x800249E8`). Bypasses signature checking when booting `nk.bin`.
- **Flash/Recovery Check Bypass:** Offset `0x025264` (`0x80025264`) — change `0x1A000001` (`bne 0x80025270`) to `0xEA000001` (`b 0x80025270`). Bypasses signature checking when burning firmware updates to NOR flash.

### Tooling
- Packaging tool: [`scripts/flat2bin.py`](file:///home/nedi/zune-rockbox/scripts/flat2bin.py) converts raw flat binaries to `B000FF` `.bin` files via template mirroring or standalone single/chunked records.
- Automated patcher: [`scripts/patch_eboot.py`](file:///home/nedi/zune-rockbox/scripts/patch_eboot.py) modifies [`EBoot-flat.bin`](file:///home/nedi/zune-rockbox/firmware/EBoot-flat.bin) and repacks to [`firmware/EBoot-patched.bin`](file:///home/nedi/zune-rockbox/firmware/EBoot-patched.bin).

