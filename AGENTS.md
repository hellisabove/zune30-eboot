# Zune 30 ("Keel" — Freescale i.MX31 / Windows CE) Reverse Engineering Guidelines for Rockbox

## 1. Project Objective & Target Hardware
You are an embedded systems reverse engineering agent connected to Ghidra via the `ghidra` MCP server (LaurieWired GhidraMCP) and local repository tools via OpenCode.
Your goal is to reverse engineer the Zune 30 bootloader (`EBOOT.bin` / `.nb0`), recovery firmware, and Windows CE 5.0/6.0 kernel (`NK.EXE` / OAL) to document hardware initialization and write clean, standalone C drivers for an open-source **Rockbox** port.

- **SoC:** Freescale i.MX31 (MCIMX31L) — ARM1136JF-S core (ARMv6, Little Endian, ARM + Thumb-1).
- **PMIC / Companion:** Freescale MC13783 ("Atlas") Power Management, RTC, ADC & Audio Companion IC (connected via CSPI).
- **Audio Codec:** Wolfson WM8978 (external I2C control + SSI/I2S audio data; closely compare against Rockbox's existing Gigabeat S `imx31` + `wm8978` target).
- **Storage:** 1.8" PATA/ZIF Hard Drive (30GB Toshiba MK3008GAL) via i.MX31 ATA controller + NOR Flash (boot/recovery).
- **Display:** 3.0" QVGA (240x320) TFT LCD driven via i.MX31 IPU (Image Processing Unit) Synchronous Display Controller (SDC).

---

## 2. Freescale i.MX31 Physical & Windows CE Virtual Memory Map
When analyzing decompiled pointers (`*(volatile uint32_t *)0x...`), immediately translate between physical i.MX31 addresses and Windows CE `OEMAddressTable` virtual addresses.

### Windows CE `OEMAddressTable` Translation Rules
Windows CE maps physical memory into kernel virtual space (`0x80000000 - 0x9FFFFFFF` Cached, `0xA0000000 - 0xBFFFFFFF` Uncached; `Uncached = Cached + 0x20000000`):
- **Early Boot (`EBOOT` pre-MMU):** Accesses physical addresses directly.
- **Post-MMU (`EBOOT` & `NK.EXE`):** Uses `OEMAddressTable` triplets (`[VirtualBase, PhysicalBase, SizeInMB]`) or `OALPAtoVA()` / `MmMapIoSpace()`.
- **Common i.MX31 WinCE BSP Virtual Mapping Heuristic:**
  - Physical SDRAM `0x80000000` -> Virtual `0x80000000` (Cached) / `0xA0000000` (Uncached)
  - Physical AIPS1 `0x43F00000` -> Often mapped to Virtual `0x93F00000` (Cached) / `0xB3F00000` (Uncached) or `0xB6000000+`
  - Physical SPBA  `0x50000000` -> Often mapped to Virtual `0x95000000` (Cached) / `0xB5000000` (Uncached)
  - Physical AIPS2 `0x53F00000` -> Often mapped to Virtual `0x95300000` or `0x93F00000+` (Always verify against `OEMAddressTable` first!)

### Physical Peripheral Base Addresses
- `0x00000000 - 0x00003FFF`: Internal Boot ROM (IROM)
- `0x1FFFC000 - 0x1FFFFFFF`: Internal SRAM (16 KB)
- `0x43F00000 - 0x43FFFFFF`: **AIPS1 (Peripheral Bus 1)**
  - `0x43F00000`: AIPS1 Control
  - `0x43F80000`: I2C1 | `0x43F84000`: I2C2 | `0x43F98000`: I2C3 (Check for Wolfson WM8978 & accessory traffic)
  - `0x43F88000`: USB OTG (ARC USB 2.0 High-Speed core)
  - `0x43F8C000`: ATA Controller Control Registers (PIO/UDMA timing, taskfile regs)
  - `0x43F90000`: UART1 | `0x43F94000`: UART2 (Check for `OEMWriteDebugByte` serial output)
  - `0x43FA0000`: CSPI1 | `0x43FA4000`: CSPI2 (Check for MC13783 Atlas PMIC traffic)
  - `0x43FA8000`: KPP (Keypad Port)
  - `0x43FAC000`: **IOMUXC** (Pin Multiplexing & Pad Control — critical for Rockbox `iomux-imx31.c`)
    - `+0x000`: `IOMUXC_GPR` (General Purpose Register)
    - `+0x00C..+0x150`: `SW_MUX_CTL` registers (4 pins packed per 32-bit word, 8 bits per pin)
    - `+0x154..+0x2EC`: `SW_PAD_CTL` registers (3 pins packed per 32-bit word, 10 bits per pin)
- `0x50000000 - 0x5003FFFF`: **SPBA (Shared Peripheral Bus)**
  - `0x50004000`: SDHC1 | `0x50008000`: SDHC2
  - `0x50010000`: CSPI3
  - `0x50014000`: SSI2 | `0x50024000`: SSI1 (Audio I2S/SSI interfaces)
  - `0x50020000`: ATA DMA / FIFO
- `0x53F00000 - 0x53FFFFFF`: **AIPS2 (Peripheral Bus 2)**
  - `0x53F80000`: **CCM** (Clock Control Module — `CCMR`, `PDR0`, `PDR1`, `MPCTL`, `UPCTL`, `SPCTL`, `CGR0/1/2`)
  - `0x53F90000`: GPT (General Purpose Timer)
  - `0x53F94000`: EPIT1 | `0x53F98000`: EPIT2
  - `0x53FA4000`: GPIO3 | `0x53FCC000`: GPIO1 | `0x53FD0000`: GPIO2
    - Offsets per GPIO bank: `+0x00` `DR` (Data), `+0x04` `GDIR` (Direction: 1=Out, 0=In), `+0x08` `PSR` (Pad Status), `+0x0C` `ICR1`, `+0x10` `ICR2`, `+0x14` `IMR` (Interrupt Mask), `+0x18` `ISR` (Interrupt Status)
  - `0x53FBC000`: WDOG (Watchdog Timer — `+0x00` `WCR`, `+0x02` `WSR` `0x5555`/`0xAAAA` service sequence)
  - `0x53FC0000`: **IPU** (Image Processing Unit / LCD Controller — `IPU_CONF`, `SDC_COM_CONF`, `SDC_HOR_CONF`, `SDC_VER_CONF`, `DI_DISP_IF_CONF`)
  - `0x53FD4000`: SDMA (Smart Direct Memory Access controller)
- `0x68000000`: **AVIC** (ARM Vectored Interrupt Controller — `INTCNTL`, `NIMASK`, `INTENNUM`, `INTDISNUM`, `INTENABLEH/L`, `NIPNDH/L`)
- `0x80000000 - 0x8FFFFFFF`: CSD0 (SDRAM Bank 0 — 64MB Mobile DDR/SDRAM)
- `0xA0000000 - 0xA7FFFFFF`: CS0 (NOR Flash)
- `0xB8000000`: ESDCTL (Enhanced SDRAM Controller, `0xB8001000`) & WEIM (Wireless External Interface Module, `0xB8002000`)

---

## 3. Windows CE Bootloader (`EBOOT`) & Kernel (`NK.EXE`) Signatures
Use these structural anchors to rapidly orient yourself in stripped binaries:
1. **ROM Header (`ECEC` Signature):** At offset `0x40` from the image base, look for `0x43454345` (`"ECEC"`). The next 32-bit word (`0x44`) is `pTOC` (virtual pointer to the `ROMHDR` structure), followed by `pTOC` physical offset.
2. **Locating `OEMAddressTable`:**
   - Search disassembly for `MCR p15, 0, rX, c2, c0, 0` (setting TTBR0) or `Startup` / `KernelStart`.
   - Just before enabling the MMU (`MCR p15, 0, rX, c1, c0, 0`), a pointer to `OEMAddressTable` is loaded into `r0` (for `KernelStart` in `NK.EXE`) or iterated over in a loop to build the L1 page table (`0x4000` bytes).
   - Confirm the table by checking for consecutive 12-byte entries (`uint32_t vaddr, uint32_t paddr, uint32_t size_mb`) where `vaddr >= 0x80000000` and the table terminates with `{0, 0, 0}`.
3. **Standard Microsoft `BLCommon` Call Flow (in `EBOOT`):**
   - `StartUp` (ASM) -> `BootloaderMain` (`BLCommon`) -> calls OEM hooks in exact order:
     1. `OEMDebugInit()` (initializes UART or USB debug output)
     2. `OEMPlatformInit()` (initializes clocks, GPIO, PMIC, LCD splash screen, storage/ATA/Flash, buttons)
     3. `OEMPreDownload()` (decides whether to boot from local storage/NAND/HDD or enter USB/recovery mode)
     4. `DownloadImage()` -> `OEMReadData()` / `OEMVerifyMemory()` / `OEMLaunch()`

---

## 4. Reverse Engineering Workflow

### Phase 1: Bootloader & Recovery Triage
1. **Entry & `OEMAddressTable`:** Check the image base vector (`B start`). Follow to the MMU page-table builder, extract the complete `OEMAddressTable`, and document all virtual-to-physical mappings before decompiling C functions.
2. **Debug String Harvesting:** Search strings (`list_strings`) for debug messages (`ERROR:`, `INFO:`, `OEM`, `EBOOT`, `ATA`, `PMIC`, `I2C`). Use `list_xrefs_to` on the formatting strings to immediately identify `EdbgOutputDebugString` / `NKvDbgPrintfW` and rename calling functions.
3. **Clock & SDRAM Init:** Trace writes to `CCM` (`0x53F80000`) and `ESDCTL` (`0xB8001000`) to document exact MCU/USB/Serial PLL frequencies (`MPCTL`, `UPCTL`, `SPCTL`) and peripheral clock dividers (`PDR0`, `PDR1`).

### Phase 2: Rockbox Subsystem Extraction Checklist
Prioritize extracting exact register values, bitmasks, and execution order for these Rockbox files (use `target/arm/imx31/gigabeat-s/` in Rockbox as your architectural baseline):
- **IOMUX & GPIO (`iomux-imx31.c` / `gpio-imx31.c`):** Decode packed writes to `0x43FAC000`. Calculate the pin index from the register offset and byte lane (`(offset - 0x0C) * 4 + byte_lane`), and record the output/input mux mode.
- **MC13783 Atlas PMIC (`pmic-mc13783.c`):**
  - Locate the CSPI transfer routine (usually polling `CSPI_INT` / `CSPI_TEST` or `CSPI_CONREG` bit 2 `XCH`).
  - **MC13783 32-bit SPI Frame Format:**
    - `Bit 31`: R/W flag (`1` = Write, `0` = Read)
    - `Bits 30:25`: 6-bit Register Address (`0` to `63`, i.e., `(word >> 25) & 0x3F`)
    - `Bit 24`: Reserved (`0`)
    - `Bits 23:0`: 24-bit Register Data (`word & 0xFFFFFF`)
  - Map register indices to standard Atlas names (`REG_INTERRUPT_STATUS_0 = 0`, `REG_POWER_CTL_0 = 13`, `REG_REGULATOR_SETTING_0 = 30`, `REG_REGULATOR_MODE_0 = 32`, `REG_REGULATOR_MODE_1 = 33`, `REG_CHARGER = 48`, `REG_LED_CTL_0 = 51`, etc.).
- **LCD & Backlight (`lcd-zune30.c` / `backlight-zune30.c`):** Trace IPU (`0x53FC0000`) SDC/DI timing configuration, panel SPI initialization commands, and Atlas PMIC LED/backlight current sink registers (`REG_LED_CTL_0..5`).
- **ATA / Hard Drive (`ata-imx31.c`):** Document HDD power rail enable (GPIO or Atlas GPO/Regulator), ATA reset pin, and timing registers at `0x43F8C000` (`TIME_CONFIG0..5`).
- **Audio Codec (`wm8978.c` / `audio-zune30.c`):** Trace I2C writes (7-bit slave address `0x1A` / 8-bit `0x34` for WM8978, where 9-bit register data is split across the 2-byte I2C payload: `[ (reg << 1) | (data >> 8), data & 0xFF ]`), SSI1/SSI2 clock routing, and headphone detect GPIO/ADC.

---

## 5. Strict GhidraMCP Tool Usage Rules (LaurieWired Server)
To keep context usage low and prevent failed tool calls, follow these exact conventions:

1. **Use Address-Based Tools by Default:**
   - Prefer `decompile_function_by_address(address="0x...")` over `decompile_function(name="...")` whenever you have an address from an xref or disassembly.
   - Prefer `rename_function_by_address(function_address="0x...", new_name="...")` over `rename_function(old_name="...", new_name="...")` to avoid errors when default `FUN_` names change.
   - Always pass hex addresses in `"0x80001234"` format.
2. **Paginate Lists Strictly:**
   - Never call `list_methods`, `list_functions`, `list_strings`, or `list_data_items` without small `offset` and `limit` parameters (e.g., `limit=50`).
   - Prefer targeted searches (`search_functions_by_name`) over dumping thousands of symbols into context.
3. **Decompile + Disassemble Pair for Low-Level Code:**
   - Ghidra's decompiler often hides ARM coprocessor instructions (`MCR`/`MRC p15`) as `coprocessor_move(...)` or strips volatile loop nuances. Whenever a function manipulates MMU, caches, interrupts, or tight hardware polling loops, call `disassemble_function(address="0x...")` alongside `decompile_function_by_address`.
4. **Always Commit Findings Back to Ghidra Immediately:**
   - Do not just explain a function in chat—persist your discoveries in the Ghidra database during the same turn:
     - Call `rename_function_by_address` using the project naming scheme:
       - `oem_` / `oal_` for WinCE OAL routines (`oem_init_clock_tree`, `oal_pa_to_va`)
       - `<subsystem>_<action>` for hardware drivers (`imx31_iomux_set_pin`, `mc13783_write_reg`, `ata_wait_busy`, `wm8978_i2c_write`)
       - `maybe_<name>` when confidence is below 80%
     - Call `rename_variable` to replace `param_1`, `uVar2`, `puVar3` with meaningful names (`reg_addr`, `val_24bit`, `cspi_base`).
     - Call `set_decompiler_comment(address="0x...", comment="...")` on key MMIO lines to record the physical register name and decoded bitfields (e.g., `"CCM_PDR0 (0x53F80004): MCU_PODF=0, MAX_PODF=2, IPG_PODF=1"`).
5. **Preserve Dual Addresses in Reports & Code Comments:**
   - Every time you document a function or write a Rockbox C snippet, include a header comment citing both the virtual and physical addresses:
     `/* Reversed from EBOOT @ VA 0x80014210 (PA 0x80014210) */`
