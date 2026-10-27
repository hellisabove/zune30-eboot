# Standalone Freescale i.MX31 Spansion/CFI NOR Flash Driver

A standalone, freestanding C driver for the Spansion/CFI NOR Flash memory interface on the Freescale i.MX31 (ARM1136JF-S) SoC, reverse-engineered from the Microsoft Zune 30 ("Keel") bootloader.

---

## Hardware Specifications

| Parameter | Value |
| :--- | :--- |
| **SoC** | Freescale i.MX31 (MCIMX31L / ARM1136) |
| **Bus Interface** | WEIM (Wireless External Interface Module) CS0 |
| **Physical Base** | `0xA0000000` |
| **Bus Width** | 16-bit (halfword access) |
| **Sector 0 (EBoot)** | `0x00000000` – `0x0003FFFF` (256 KB) |
| **Recovery Partition**| `0x00080000` – `0x001FFFFF` (1.5 MB) |
| **Factory Config** | `0x00050000` – `0x0007FFFF` (Region 10) |

---

## Reverse Engineering Origin

All command timings, polling algorithms, and status register definitions were extracted from the stock Zune 30 `EBoot-flat.bin` firmware:

- **CFI Identification (`FUN_8001cce8`):** Queries CFI signature `QRY` at offset `0x55` / `0x98`.
- **Sector Erase Sequence (`FUN_8001c778`):** Spansion unlock and erase sequence (`0x555/0xAA`, `0x2AA/0x55`, `0x555/0x80`, `0x555/0xAA`, `0x2AA/0x55`, `sec/0x30`), polling DQ3 for timer start and DQ7/DQ5 for completion.
- **Word Program Sequence (`FUN_8001cac8`):** Spansion word programming (`0x555/0xAA`, `0x2AA/0x55`, `0x555/0xA0`), polling DQ7 and DQ5 error timeouts.

---

## Project Structure

```
.
├── .gitignore
├── LICENSE
├── Makefile            # Builds static library build/libnor_flash.a
├── README.md           # This documentation
├── include/
│   └── nor_flash.h     # Public driver API & hardware constants
├── src/
│   └── nor_flash.c     # Standalone C driver implementation
└── examples/
    └── flash_example.c # Integration example
```

---

## API Overview

```c
#include "nor_flash.h"

// 1. Check chip presence via Common Flash Interface (CFI)
bool nor_flash_query_cfi(volatile uint16_t* base);

// 2. Erase an entire sector (resets all bytes to 0xFFFF)
bool nor_flash_erase_sector(volatile uint16_t* base, uint32_t sector_offset_bytes, uint32_t sector_size_bytes);

// 3. Program a single 16-bit word without whole-sector erase (pure 1 -> 0 bit flips)
bool nor_flash_program_word(volatile uint16_t* base, uint32_t offset_halfwords, uint16_t val);

// 4. Program a contiguous byte buffer
bool nor_flash_program_buffer(volatile uint16_t* base, uint32_t target_offset_bytes, const uint8_t* data, uint32_t len);

// 5. Verify flash data byte-for-byte
bool nor_flash_verify_buffer(volatile const uint16_t* base, uint32_t target_offset_bytes, const uint8_t* data, uint32_t len);
```

---

## Build Instructions

### Compile Static Library
```bash
make
```
Produces `build/libnor_flash.a`.

### Cross-Compile for ARM Bare-Metal / Rockbox
```bash
make CC=arm-none-eabi-gcc AR=arm-none-eabi-ar
```

### Syntax and Type Validation
```bash
make check
```

---

## License

MIT License. See [LICENSE](LICENSE) for details.
