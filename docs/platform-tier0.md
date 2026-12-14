# Zune 30 Tier-0 platform foundation

The Tier-0 layer is the SoC setup that every other driver depends on:
clocks, SDRAM, MMU map, interrupts, GPIO and pin muxing. It was extracted
from `nk.exe` inside `firmware/nk.bin` and cross-checked against
`firmware/EBoot-flat.bin`.

> **Status:** exact register values extracted; live hardware validation is
> still pending. The drop-in Rockbox target compiles against stubs but has
> not been booted.
>
> **Read with:** [hardware and boot chain](hardware.md)
> for the board context, and [driver plan](rockbox-driver-plan.md) for
> the next layers.

## 1. Reproduce and generated artifacts

```sh
python3 src/tools/parse_nk_platform.py firmware/nk.bin src/platform/zune30 --json
```

```text
src/platform/zune30/oemaddresstable.csv   exact Windows CE virtual/physical map
src/platform/zune30/startup-writes.csv    early register writes with VA + value
src/platform/zune30/iomuxc.csv            195 IOMUXC register writes
src/platform/zune30/iomuxc-pins.csv       packed fields expanded per pin slot
src/platform/zune30/gpio-defaults.csv     GPIO1/2/3 direction/data
src/platform/zune30/pad-names.txt         U-Boot i.MX31 pad-group names
```

Source: the `nk.exe` module at load address `0x88200000` (`kern.pdb`).
Startup code is at `0x88201000`; the register tables come from the literal
pool at `0x88201A70..0x88201D30`.

## 2. OEMAddressTable

Exact table from `nk.exe` (the EBoot table matches):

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

Derived VAs that matter for Rockbox:

| Block | PA | Cached VA | Uncached VA |
| :--- | ---: | ---: | ---: |
| CCM | `0x53F80000` | `0x9FF80000` | `0xBFF80000` |
| IPU | `0x53FC0000` | `0x9FFC0000` | `0xBFFC0000` |
| GPIO3 | `0x53FA4000` | `0x9FFA4000` | `0xBFFA4000` |
| GPIO1 | `0x53FCC000` | `0x9FFCC000` | `0xBFFCC000` |
| GPIO2 | `0x53FD0000` | `0x9FFD0000` | `0xBFFD0000` |
| SDMA | `0x53FD4000` | `0x9FFD4000` | `0xBFFD4000` |
| WDOG | `0x53FDC000` | `0x9FFDC000` | `0xBFFDC000` |
| CSPI3 | `0x53F84000` | `0x9FF84000` | `0xBFF84000` |
| IOMUXC | `0x43FAC000` | `0x9BFAC000` | `0xBBFAC000` |
| ATA | `0x43F8C000` | `0x9BF8C000` | `0xBBF8C000` |
| UART1 | `0x43F90000` | `0x9BF90000` | `0xBBF90000` |
| USB OTG | `0x43F88000` | `0x9BF88000` | `0xBBF88000` |
| CSPI2 | `0x50010000` | `0x9C010000` | `0xBC010000` |
| SDHC1 | `0x50004000` | `0x9C004000` | `0xBC004000` |
| SDHC2 | `0x50008000` | `0x9C008000` | `0xBC008000` |
| AVIC | `0x68000000` | `0x97000000` | `0x97000000` |
| ESDCTL | `0xB8001000` | `0x97500000` | `0x97500000` |
| WEIM | `0xB8002000` | `0x97300000` | `0x97300000` |
| NOR | `0xA0000000` | `0x80000000` | `0xA0000000` |
| SDRAM | `0x80000000` | `0x88000000` | `0xA8000000` |

> The old AIPS2 heuristic (`0x95300000`) is not the actual map. The table
> above is the kernel's own OEMAddressTable.

## 3. Early startup sequence

The kernel repeats the EBoot platform setup with the same literal values.
Order is significant.

### 3.1 AIPS1 / AIPS2 access control

AIPS1 `0x43F00000`, AIPS2 `0x53F00000`:

```text
+0x24, +0x28, +0x2C           = 0
+0x40, +0x44, +0x48, +0x4C    = 0
+0x50                          = 0
+0x20                          = 0x40000000
+0x00, +0x04                   = 0x77777777
```

`0x43F04000` block (MAX/AXI control, exact name TBD):

```text
+0x000, +0x100, +0x200, +0x300, +0x400 = 0x00302154
+0x010, +0x110, +0x210, +0x310, +0x410 = 0x00000010
+0x800, +0x900, +0xA00, +0xB00, +0xC00, +0xD00 = 0x00000001
```

### 3.2 SPBA

SPBA `0x5003C000`: startup writes `0x00000007` to 15 consecutive words at
`+0x000..+0x038`, polling each until it reads `0xC0010007` before moving on.
This is the SPBA peripheral-access configuration.

### 3.3 WEIM / IPU

```text
WEIM 0xB8002000 + 0x40 = 0x0000D843
WEIM 0xB8002000 + 0x44 = 0x22252521
WEIM 0xB8002000 + 0x48 = 0x22220A00
IPU  0x53FC0000 + 0x00 = 0x00000040
```

Later:

```text
NOR  0xA0000000 (16-bit) = 0xF0F0      /* AMD reset/read-array */
WEIM 0xB8002000 + 0x00 = 0x00800F04    /* CS0 U */
WEIM 0xB8002000 + 0x04 = 0x28000D01    /* CS0 L: DSZ=101, CSEN=1 */
WEIM 0xB8002000 + 0x08 = 0x00060080    /* CS0 A */
WEIM 0xB8002000 + 0x60 = 0x00000000
```

### 3.4 CCM

| Offset | Register | Value |
| ---: | :--- | ---: |
| `0x00` | CCMR | `0x1D270E6C` |
| `0x04` | PDR0 | `0xFF841E5B` |
| `0x08` | PDR1 | not written |
| `0x0C` | RCSR | read; if bit 4 clear, set bit 4 (`FPM_EN`) |
| `0x10` | MPCTL | `0x00082407` |
| `0x14` | UPCTL | `0x007C1822` |
| `0x18` | SPCTL | `0x00021C01` |
| `0x1C` | COSR | `0x00000286`, later `0x00000086` |
| `0x20` | CGR0 | `0x0030FCC0` |
| `0x24` | CGR1 | `0xC0C00C00` |
| `0x28` | CGR2 | `0xFFFFC300` |
| `0x60` | PMCR1 | read-modify: `(old & ~0x1E00) \| 0x1800` |

This corrects the older note that assigned `0x1D270E6C` to COSR and
`0x00021C01` to CCMR. The code writes `0x1D270E6C` to offset `0x00` and
`0x00021C01` to offset `0x18`; the table above is the actual byte-address
mapping. Copy the raw writes first; exact PLL frequency decode can follow.

### 3.5 AVIC

EBoot initialises the AVIC at `0x68000000` before jumping to the kernel:

```text
AVIC + 0x10 = 0    /* INTENABLEH */
AVIC + 0x14 = 0    /* INTENABLEL */
AVIC + 0x18 = 0    /* INTTYPEH */
AVIC + 0x1C = 0    /* INTTYPEL */
AVIC + 0x50 = 0    /* NIPNDH */
AVIC + 0x54 = 0    /* NIPNDL */
AVIC + 0x20..0x3C = 0   /* NIPRIORITY7..0 */
```

Rockbox's `avic-imx31.c` can use the same sequence.

### 3.6 SDRAM / ESDCTL

`nk.exe` performs the i.MX31 SDRAM initialisation at `0x882018C8`:

```text
ESDCTL 0xB8001000 + 0x04 = 0x0079E72F   /* ESDCFG0 */
ESDCTL 0xB8001000 + 0x10 = 0x00000000   /* ESDMISC */
delay 0x500 loops
ESDCTL + 0x00 = 0x92100000              /* precharge */
write 0 to 0x80000F00
ESDCTL + 0x00 = 0xA2100000              /* auto-refresh */
write 0 to 0x80000000 twice
ESDCTL + 0x00 = 0xB2100000              /* load mode register */
write byte 0 to 0x80000033
write byte 0 to 0x81000000
ESDCTL + 0x00 = 0x82126C80              /* normal operation */
```

This is cold-boot only. If EBoot or a Rockbox bootloader already initialised
SDRAM, do not repeat it while executing from SDRAM.

### 3.7 GPIO defaults

| Bank | GDIR | DR |
| :--- | ---: | ---: |
| GPIO1 | `0x65600001` | `0x61600000` |
| GPIO2 | `0x00011200` | `0x00010000` |
| GPIO3 | `0x03F1F0EB` -> later `0x03F170EF` | `0x03210008` |

A later read-modify-write clears GPIO1 bit 24:

```c
GPIO1_DR &= ~(1u << 24);
```

## 4. IOMUXC table

`nk.exe` writes the IOMUXC block at `0x43FAC000` from `0x88201244` to
`0x882018AC`, including late writes at offsets `0x224` and `0x2F8`:

* `IOMUXC + 0x08 = 0x04000228` (GPR)
* 195 register writes total
* `SW_MUX_CTL` region: `0x00C..0x150`
* `SW_PAD_CTL` region: `0x154..0x308`

The i.MX31 packs fields:

* **MUX:** 4 pins per 32-bit register, 8 bits per pin.
  `pad = register_index * 4 + lane`
* **PAD:** 3 pins per 32-bit register, 10 bits per pin.
  `pad = register_index * 3 + lane`

The generated `iomuxc-pins.csv` expands both. `pad` is the actual pin index
(the same numbering Rockbox uses in `enum IMX31_IOMUXC_PINS`), `name` is the
U-Boot/Rockbox pin name where available, and `register`/`lane` point back to
the packed register. Some pin indices have no U-Boot name (reserved or
unlisted); those are left blank. The raw `iomuxc.csv` uses `index` for the
register index.

Useful groups visible in the table:

```text
CSPI3_*        PMIC/SPI pin group (instance naming caveat)
USBOTG_*       USB OTG
USBH2_*        USB host 2
LD0..LD17      LCD data
HSYNC/VSYNC0   LCD sync
CONTRAST       LCD contrast
KEY_COL/ROW    keypad matrix
UART1 RXD/TXD  debug serial
SD1_*          SDHC / SDIO
CS0..CS5, EB0/EB1, OE, LBA, DQM*   external memory bus
```

Example per-pin rows:

```text
pin 0  MX31_PIN_TTM_PAD       mux  0x00C lane 0  0x12
pin 1  MX31_PIN_CSPI3_SPI_RDY mux  0x00C lane 1  0x00
pin 2  MX31_PIN_CSPI3_SCLK    mux  0x00C lane 2  0x12
pin 4  MX31_PIN_CSPI3_MOSI    mux  0x010 lane 0  0x12
pin 33 MX31_PIN_DRDY0         mux  0x02C lane 1  0x10
pin 34 MX31_PIN_FPSHIFT       mux  0x02C lane 2  0x10
```

The raw `iomuxc.csv` is authoritative; `iomuxc-pins.csv` is a decoded view.

## 5. Timers, SDMA and watchdog: current status

The kernel's startup literal pool does not contain `GPT1 (0x53F90000)`,
`EPIT1 (0x53F94000)`, `EPIT2 (0x53F98000)`, `SDMA (0x53FD4000)` or
`WDOG (0x53FDC000)`. Those blocks are therefore either:

* accessed through CEDDK/driver abstractions with different VA/base tables,
* handled by the ARM11 private timer/CP15, or
* left to the drivers (`wavedev`, `pmc_atapi`, `pmc_pm`, `misc_pdk`).

For the Rockbox port:

* reuse the Gigabeat S i.MX31 timer/SDMA/watchdog code,
* verify the clock gates/parents from the CCM values above,
* validate the watchdog state on hardware before relying on long NOR/HDD
  operations.

This is an open item, not a blocker: the hardware blocks and Rockbox code
exist; only the Zune-specific enablement/clocking remains to be confirmed.

## 6. Rockbox integration plan

The drop-in target is in
[`src/platform/zune30/rockbox/firmware/target/arm/imx31/zune30/`](../src/platform/zune30/rockbox/firmware/target/arm/imx31/zune30/).
It contains `system-zune30.c`, `ccm-zune30.c`, `iomuxc-zune30.c`,
`gpio-zune30.c`, `zune30-platform.h`, `system-target.h`, `gpio-target.h` and
a README. The platform files compile with an ARM cross compiler against a
minimal stub; they still need to be wired into a real Rockbox tree.

1. **MMU/memory map:** use the OEMAddressTable above. Map SDRAM cached and
   uncached; map NOR, CCM, IOMUXC, GPIO, AVIC, ESDCTL, WEIM, ATA, IPU.
2. **Startup:** port the AIPS/SPBA/CCM/ESDCTL sequence into the Zune target's
   `system-imx31.c` (or a Zune-specific init) and match the EBoot values.
3. **Pinmux:** generate an `iomux-imx31.c`-style table from
   `src/platform/zune30/iomuxc-pins.csv`, but map the group names to the actual
   Zune signals using the schematic. Start with UART1, CSPI, KPP, LCD, USB,
   SDHC, ATA and GPIO groups.
4. **GPIO defaults:** apply the GPIO1/2/3 GDIR/DR values and document the
   later RMW bits.
5. **AVIC:** initialise as EBoot does; then let Rockbox's interrupt setup
   take over.
6. **Timers/SDMA/WDOG:** reuse Gigabeat S code; verify clocks and watchdog on
   hardware.

## 7. Hardware validation checklist

- [ ] Build with `ZUNE30` and no duplicate/missing symbols.
- [ ] UART1 `0x43F90000` debug output.
- [ ] Read back IOMUXC and GPIO after `zune30_platform_init()`.
- [ ] GPT 1 MHz tick / `udelay` accuracy.
- [ ] Watchdog state.
- [ ] Compare live `regs-ccm.bin` / `regs-iomuxc.bin` / `regs-gpio*.bin`
      with the CSV tables.
- [ ] `lcd`, `ata`, `button`, `audio` drivers added one at a time.

## 8. Open questions

1. Exact PLL frequencies from CCMR/PDR0/MPCTL/UPCTL/SPCTL (raw values above).
2. The `0x43F04000` block's official name/field layout.
3. Which GPT/EPIT the OS uses, if any, and the SDMA channel allocation.
4. Watchdog enable/disable policy.
5. Whether the bootloader leaves CCM/ESDCTL in a state Rockbox can inherit
   or must fully reinitialise.
6. IOMUXC lane-to-signal mapping for the packed groups.
