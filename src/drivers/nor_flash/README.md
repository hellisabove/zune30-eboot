# Spansion/CFI NOR flash driver (Zune 30 / i.MX31)

Standalone, freestanding driver for the 2 MiB 16-bit NOR flash on the Zune 30
("Keel") main board. It was reconstructed from the Microsoft EBoot bootloader
in `firmware/EBoot-flat.bin`, not from a datasheet-only design.

> **Status:** compiles for ARM and host; host-side logic tests pass. It has
> **not** been run on a Zune 30 here. Treat the first hardware write as an
> experiment with a direct programmer/clip available.
>
> **Read with:** [boot security](../../../docs/boot-security.md) for the
> flash rules and [device testing](../../../docs/device-testing.md)
> for the Windows CE helper.

```text
src/drivers/nor_flash/
├── nor_flash.h      public API, board addresses, partition map
├── nor_flash.c      CFI probe, erase, program, verify
├── Makefile
├── LICENSE
└── README.md        evidence and usage

src/helper/
├── zune30_nor_tool.cpp   Windows CE read-only dump/flash helper
├── wifi_exfil.c/.h       optional TCP exfiltration
└── cegcc_entry.c         CeGCC entry wrapper
```

The code has no libc, no allocation and no Rockbox headers, so it can be
dropped into Rockbox, a bootloader, or a small SDRAM payload.

---

## 1. Hardware

| Item | Value |
| :--- | :--- |
| SoC | Freescale i.MX31 (ARM1136JF-S) |
| NOR | 2 MiB, 16-bit, AMD/Spansion-compatible boot-sector flash |
| Bus | WEIM CS0, **16-bit** data bus (`DSZ = 101`) |
| Physical base | `0xA0000000` (also the i.MX31 external-boot fetch address) |
| WEIM base | `0xB8002000` |
| WP# | board-strapped; the bootloader does not drive it |

The exact NOR part marking is not confirmed in this repository. The firmware
CFI probe identifies a 2 MiB AMD/Spansion-compatible part with boot-sector
geometry. Do not hard-code the sector map from a datasheet; use the CFI
values from the fitted part.

The Zune 30 boots *externally*: the ARM core fetches the first instruction
directly from CS0 at `0xA0000000`. EBoot then copies itself to SDRAM at
physical `0x80040000` (`VA 0x88040000` after the MMU comes up).

### Address translation used in this document

The flat image `EBoot-flat.bin` is linked at **VA `0x88040000`**:

```text
file offset = VA - 0x88040000
VA          = file offset + 0x88040000
PA (SDRAM)  = file offset + 0x80040000
PA (XIP)    = file offset + 0xA0000000
```

This is confirmed by the ROM header (`pTOC = 0x8806FBC4`, which lands at file
offset `0x2FBC4`) and by the image's internal string pointers (for example
`0x880498B0` points at `"DisplaySplashScreen..."` at file offset `0x98B0`).

> Older notes in this repository use `0x8000xxxx` for EBoot functions. Those
> are neither the linked VA nor the physical address; they are just
> `file offset + 0x80000000`. Add `0x08040000` to get the real VA.

---

## 2. What is in NOR (and what is not)

The NOR bootloader is the **flat** 256 KiB XIP image, starting with
`FE 07 00 EA` (`0xEA0007FE`, `b +0x2000`). It is not a Windows CE `B000FF`
container. `B000FF` is only the stock updater/download format; the direct
helper writes the flat image.

If a dump starts with `B000FF\n`, it is a wrapper image, not the NOR boot
image. Do not write it at NOR offset 0.

---

## 3. Evidence taken from EBoot

### 3.1 WEIM CS0 setup

The reset path writes the CS0 configuration at file offsets `0x21F8..0x2210`
(VA `0x880421F8..0x88042210`):

| WEIM register | Offset | Value |
| :--- | :--- | :--- |
| CSCR0 U | `0xB8002000` | `0x00800F04` |
| CSCR0 L | `0xB8002004` | `0x28000D01` |
| CSCR0 A | `0xB8002008` | `0x00060080` |

Decoding `CSCR0 L` with the i.MX31 layout (`oea<<28 | oen<<24 | ebwa<<20 |
ebwn<<16 | csa<<12 | ebc<<11 | dsz<<8 | csn<<4 | psr<<3 | cre<<2 | wrap<<1 |
csen`):

* `DSZ = 101` → 16-bit port on `D[15:0]`
* `CSEN = 1` → chip select enabled
* `EBC = 1` → external bus controller mode

Before those writes, the boot code also performs a 16-bit write of `0xF0F0`
to `0xA0000000` (file offset `0x21EC..0x21F4`). That is the AMD/Spansion
`0xF0` reset/read-array command duplicated across the 16-bit bus. This proves
the NOR is already in AMD command mode at reset.

### 3.2 CFI probe

`FUN_8805CCE8` (file `0x1CCE8`) implements the CFI query. It probes all
possible bus widths by writing `0x98` and looking for `"QRY"` at the
corresponding CFI word addresses, then parses:

| CFI word offset | Meaning | EBoot use |
| :--- | :--- | :--- |
| `0x10/0x11/0x12` | `"QRY"` | presence check |
| `0x13` | primary command set | `2` = AMD/Fujitsu |
| `0x27` | device size (log2 bytes) | `1 << value` |
| `0x2A` | max multi-byte write | `1 << value` |
| `0x2C` | number of erase regions | loop count (max 8) |
| `0x2D + 4*i` | region info (Y = count-1, Z = size/256) | size `= Z << 8`, count `= Y + 1` |

The parsed geometry is kept in an `0x58`-byte structure:

```text
u32[0]  access width in bytes (1/2/4)
u32[1]  command duplication width (1/2)
u32[2]  CFI primary command set
u32[3]  device size
u32[4]  max write size
u32[5]  erase region count
u32[6..13]   block size per region
u32[14..21]  block count per region
```

### 3.3 Command sequences

The low-level command writer is `FUN_8805C5E8` (file `0x1C5E8`). It takes
`(base, word_address, command, bus_width, device_width)` and duplicates the
command byte for x16/x32 parts, exactly like a normal CFI driver.

AMD/Spansion path (the fitted part):

| Operation | Sequence |
| :--- | :--- |
| Reset / read array | `0xF0` |
| CFI query | `0x98` @ `0x55` (EBoot uses `0x5555`) |
| Autoselect | `0xAA`@`0x555`, `0x55`@`0x2AA`, `0x90`@`0x555` |
| Program word | `0xAA`@`0x555`, `0x55`@`0x2AA`, `0xA0`@`0x555`, data |
| Sector erase | `0xAA`@`0x555`, `0x55`@`0x2AA`, `0x80`@`0x555`, `0xAA`@`0x555`, `0x55`@`0x2AA`, `0x30`@sector |
| Status | poll DQ7 (`0x80`), DQ5 (`0x20`); EBoot also watches DQ3 (`0x08`) during erase |

Intel path (implemented for completeness, not used by this board):

| Operation | Sequence |
| :--- | :--- |
| Program word | `0x40`, data, `0x70`, poll |
| Erase | `0x50`, `0x20`@sector, `0xD0`@sector, poll |

The high-level EBoot flow is:

* `FUN_8805D010` — erase every block in a range.
* `FUN_8805D258` — program a range word by word, poll status, then read the
  whole range back and compare.
* `FUN_8805D010` + `FUN_8805D258` are wrapped by `FUN_8806636C` and
  `FUN_880661CC` (file `0x261CC`) for a whole image.

This driver follows the same "program, poll, verify whole range" policy.

### 3.4 Flash partition map (from `FUN_8806747C`, file `0x2747C`)

EBoot has a region table that maps download region IDs to addresses and
sizes. The flash entries are:

| Region ID | Base | Size | Purpose |
| :--- | :--- | :--- | :--- |
| 10 | `0xA0000000` | `0x200000` | whole 2 MiB NOR |
| 11 | `0xA0000000` | `0x040000` | EBoot (256 KiB) |
| `0x67` | `0xA0040000` | `0x010000` | **BOOT_CFG**: 352-byte config block in a 64 KiB erase block |
| `0x69` | `0xA0050000` | `0x010000` | unnamed 64 KiB (DRM area) |
| `0x6B` | `0xA0060000` | `0x010000` | unnamed 64 KiB (DRM area) |
| `0x6A` | `0xA0070000` | `0x010000` | unnamed 64 KiB (DRM area) |
| `0x65` | `0xA0080000` | `0x180000` | recovery image / NK image (1.5 MiB) |

`BOOT_CFG` is at flash offset `0x40000` (PA `0xA0040000`). It is
unauthenticated and selects the boot source, the debug UART address and the
KITL settings. `WriteBootConfig` erases and rewrites its whole 64 KiB block.
Do not repurpose that block in Rockbox without preserving the boot source.

The update path (`OEMPreDownload` + `FUN_8806505C`, file `0x2505C`) looks
for `eboot.bin`, `recovery.bin` and `nk.bin`, verifies the MinCrypt signature,
and then calls `FUN_88064E84` (file `0x24E84`) to erase/program the NOR. The
region table above is what it uses to validate the target address.

---

## 4. API

```c
#include "nor_flash.h"

static nor_flash_t nor;

/* Only when the WEIM was not already programmed (for example a payload
 * that runs before EBoot). Do not execute from NOR while doing this. */
nor_weim_init();

/* nor.base = 0 selects the board default NOR_BASE (0xA0000000).
 * If the NOR is mapped at a runtime address (Windows CE VirtualCopy,
 * Linux ioremap, ...), set it before init: */
/* nor_flash_attach(&nor, (uint32_t)mapped_nor); */

if (!nor_flash_init(&nor))
    panic("no CFI flash");

nor_flash_read_id(&nor);          /* optional: manufacturer/device ID */
nor_flash_read(&nor, NOR_EBOOT_OFFSET, buf, sizeof(buf));

/* Erase + program an image into the NK slot. */
if (!nor_flash_erase_range(&nor, NOR_NK_OFFSET, image_len))
    panic("erase failed");
if (!nor_flash_program(&nor, NOR_NK_OFFSET, image, image_len))
    panic("program failed");

/* Optional helpers. */
if (nor_flash_is_blank(&nor, NOR_NK_OFFSET, NOR_NK_SIZE))
    ...
nor_flash_reset(&nor);
```

`nor_flash_program()` requires the target range to be erased. It handles
odd addresses and odd lengths by programming the untouched byte as `0xFF`.

`nor_flash_erase_sector()` erases one CFI sector and checks the whole sector
for `0xFF` afterwards. `nor_flash_erase_range()` walks the CFI geometry, so
it works for both uniform and boot-sector parts.

### Geometry dump

```c
nor_sector_t list[NOR_MAX_SECTORS];
uint32_t n = nor_flash_sectors(&nor, list, NOR_MAX_SECTORS);
/* n == 0 means the array was too small */
```

On a bottom-boot 2 MiB part the expected CFI geometry is one 16 KiB region,
two 8 KiB regions, one 32 KiB region and thirty-one 64 KiB regions
(35 sectors, 2 MiB total). The driver does not hard-code this; always trust
the CFI values from the part on the board.

---

## 5. Build

```sh
make          # host build (syntax/type check)
make arm      # arm-none-eabi build, -march=armv6 -marm
make check    # -fsyntax-only
```

Equivalent direct commands:

```sh
arm-none-eabi-gcc -c -std=c99 -Wall -Wextra -Werror -O2 \
    -march=armv6 -marm nor_flash.c

gcc -c -std=c99 -Wall -Wextra -Werror -O2 -DNOR_BASE=0x10000000 nor_flash.c
```

The ARM object is about 3 KiB of code with no `.data` or `.bss`.

---

## 6. Safety notes

1. **Never erase or program NOR while executing from it.** EBoot runs XIP
   from CS0 until it copies itself to SDRAM. A flasher must execute from
   SDRAM (or from the HDD/USB path) before touching sector 0.
2. **Reconfiguring WEIM CS0 while fetching from CS0 will crash the CPU.**
   `nor_weim_init()` is only for code already running from SDRAM. If EBoot
   already configured CS0, do not call it again.
3. `NOR_POLL_LIMIT` is a loop-count timeout, not a calibrated timer. For a
   production Rockbox target, use the i.MX31 GPT/EPIT to enforce real
   millisecond timeouts.
4. The erase routine erases exactly the CFI sector containing the offset.
   Do not pass an unaligned length and assume the rest of the sector is
   preserved; erase is whole-sector by nature.
5. `WP#` is not driven by this driver. If the board ties it low, the first
   16 KiB sector may be hardware-protected and erase will fail.

---

## 7. Using a runtime mapping (Windows CE / zuneslayer)

The zuneslayer native app cannot assume the NOR is at `0xA0000000`: it maps
the physical range with `VirtualCopy()` and receives an arbitrary user VA.
Use the runtime base:

```c
nor_flash_t nor = {0};

/* PAGE_PHYSICAL source is the physical address shifted right by 8. */
VirtualCopy((LPVOID)nor_va, (LPVOID)(0xA0000000u >> 8), 0x200000,
            PAGE_READWRITE | PAGE_NOCACHE | PAGE_PHYSICAL);

nor_flash_attach(&nor, (uint32_t)nor_va);
if (!nor_flash_init(&nor)) { /* abort */ }

/* The mapping is uncached, so the driver's 16-bit accesses are safe. */
nor_flash_erase_range(&nor, NOR_EBOOT_OFFSET, NOR_EBOOT_SIZE);
nor_flash_program(&nor, NOR_EBOOT_OFFSET, image, NOR_EBOOT_SIZE);
```

The same pattern maps the IIM page (`0x5001C000`, 4 KiB) for fuse reads.
Always map with `PAGE_NOCACHE`; cached device memory will not see the flash
status bits correctly.

A complete Windows CE helper is in
[`zune30_nor_tool.cpp`](../../helper/zune30_nor_tool.cpp). It defaults
to read-only: it dumps EBoot, the full NOR (optional) and the IIM page, and
only flashes when both `DUMP_ONLY` and `ALLOW_FLASH` are changed. It uses
`nor_flash_erase_range()` over the whole 256 KiB EBoot region, not a single
sector erase.

The helper's flash path also refuses a payload that differs from the live
EBoot outside the two patch sites. That prevents a wrong-build image from
being written; patch the live dump instead.

The helper also has an optional WiFi exfiltration mode: after the read-only
dump it can send the files to `src/tools/wifi_receive.py` over TCP using the
Zune 30's 802.11b/g module and `ws2.dll`. It is opt-in
(`USE_WIFI_EXFIL=0` by default) and never changes NOR. See
[device testing](../../../docs/device-testing.md#5-wifi-exfiltration-optional).

> The older zuneslayer template called a single-sector erase with a 256 KiB
> size. On the Zune's boot-sector NOR that only erases the first CFI sector,
> so the following program fails partway through. Use `erase_range()`.

---

## 8. Rockbox integration notes

The driver is deliberately independent of Rockbox headers. To use it in a
Rockbox Zune 30 target:

1. Copy `nor_flash.c` and `nor_flash.h` into
   `firmware/target/arm/imx31/zune30/` and add them to the target `SOURCES`.
2. Call `nor_weim_init()` from the target's early init **after** the code is
   running from SDRAM and after the CCM/IOMUX setup. Do not call it while
   executing from CS0.
3. Keep `NOR_BASE` at `0xA0000000` for an identity-mapped CS0, or override it
   to the uncached VA your MMU uses (`cached_va + 0x20000000`).
4. Replace `NOR_POLL_LIMIT` with a real timeout based on `timer_read()` or
   the i.MX31 GPT/EPIT. The loop count is only a portable fallback.
5. The EBoot partition map (`NOR_EBOOT_OFFSET`, `NOR_NK_OFFSET`, the four
   64 KiB slots) matches the bootloader's region table. If Rockbox uses a
   different layout, update only those macros; the CFI geometry is still
   discovered at runtime.
6. Do not expose erase/program to user code without a policy check. A NOR
   erase of sector 0 bricks the bootloader unless you have a direct NOR
   programmer/clip (or JTAG verified to be enabled by the SJC fuses).
