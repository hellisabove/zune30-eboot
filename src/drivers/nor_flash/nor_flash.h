/*
 * nor_flash.h - standalone CFI NOR flash driver for the Zune 30 (Keel)
 *
 * Target:  Freescale i.MX31 (ARM1136JF-S) + Spansion S29AL016-class
 *          16 Mbit (2 MiB, 1M x 16) boot-sector NOR on WEIM CS0.
 *
 * Reversed from EBoot-flat.bin:
 *   - EBoot link VA  : 0x88040000 (file offset = VA - 0x88040000)
 *   - EBoot load PA  : 0x80040000 (copied there by EBoot from NOR)
 *   - NOR XIP base   : 0xA0000000 (physical, uncached, WEIM CS0)
 *
 * The register/command values in this header and in nor_flash.c were
 * taken from the bootloader:
 *   - WEIM CS0 setup in the reset path (file 0x2168..0x2210)
 *   - CFI probe         0x8805CCE8 (file 0x1CCE8)
 *   - CFI read helper   0x8805C530 (file 0x1C530)
 *   - command write     0x8805C5E8 (file 0x1C5E8)
 *   - AMD sector erase  0x8805C778 (file 0x1C778)
 *   - AMD program       0x8805CAC8 (file 0x1CAC8)
 *   - Intel program     0x8805C8EC (file 0x1C8EC)
 *   - Intel erase       0x8805C66C (file 0x1C66C)
 *   - range erase       0x8805D010 (file 0x1D010)
 *   - range program     0x8805D258 (file 0x1D258)
 *   - flash update      0x880661CC (file 0x261CC)
 *
 * This code is freestanding: no libc, no malloc, no Rockbox headers.
 */

#ifndef NOR_FLASH_H
#define NOR_FLASH_H

#include <stddef.h>

/* The zuneslayer native app is built with Visual Studio 2008 (CE 5.0 SDK).
 * VS2008 lacks <stdint.h>/<stdbool.h> in C mode, so provide minimal
 * fallbacks for that toolchain.  Newer compilers use the standard headers. */
#if defined(_MSC_VER) && _MSC_VER < 1600
typedef unsigned char  uint8_t;
typedef unsigned short uint16_t;
typedef unsigned int   uint32_t;
typedef signed int     int32_t;
typedef unsigned int   uintptr_t;
#ifndef __cplusplus
typedef unsigned char bool;
#define true  1
#define false 0
#endif
#else
#include <stdbool.h>
#include <stdint.h>
#endif

/* MSVC's C compiler wants __inline; GCC/Clang accept inline. */
#if defined(_MSC_VER) && !defined(__cplusplus)
#define NOR_FLASH_INLINE __inline
#else
#define NOR_FLASH_INLINE inline
#endif

/* ------------------------------------------------------------------ */
/* Board / SoC addresses                                              */
/* ------------------------------------------------------------------ */

/* WEIM CS0 is wired to the NOR. Same value the i.MX31 boot code uses. */
#define NOR_WEIM_BASE        0xB8002000u

/* Bootloader values for WEIM CS0 (CSCRx U / L / A on i.MX31). */
#define NOR_WEIM_CSCR0_U     0x00800F04u
#define NOR_WEIM_CSCR0_L     0x28000D01u /* DSZ=101: 16-bit on D[15:0], CSEN=1 */
#define NOR_WEIM_CSCR0_A     0x00060080u

/*
 * Physical address of the NOR array (WEIM CS0).  On the Zune 30 this is
 * also the address the i.MX31 fetches the reset vector from.
 *
 * In a WinCE-style mapping the cached alias used by the bootloader is
 * 0x80000000 and the uncached alias is cached + 0x20000000 = 0xA0000000.
 * Rockbox usually runs with the peripheral/flash region identity mapped,
 * so 0xA0000000 works directly.  Override at build time if your MMU
 * setup maps CS0 somewhere else.
 */
#ifndef NOR_BASE
#define NOR_BASE             0xA0000000u
#endif

#define NOR_UNCACHED_OFFSET  0x20000000u

/* ------------------------------------------------------------------ */
/* NOR layout used by EBoot (region IDs from FUN_8806747C)            */
/* ------------------------------------------------------------------ */

#define NOR_EBOOT_OFFSET     0x000000u /* region 11, 256 KiB              */
#define NOR_EBOOT_SIZE       0x040000u
/* Region 0x67 is BOOT_CFG: 352 bytes used inside a 64 KiB erase block.
 * It is unauthenticated and selects boot source/debug UART. Preserve it. */
#define NOR_BOOTCFG_OFFSET   0x040000u
#define NOR_BOOTCFG_SIZE     0x000160u /* 352 bytes                       */
#define NOR_BOOTCFG_BLOCK    0x010000u /* erase unit                     */
/* Regions 0x69/0x6B/0x6A: unnamed 64 KiB blocks (DRM area). */
#define NOR_SLOT0_OFFSET     0x040000u /* legacy name: BOOT_CFG block     */
#define NOR_SLOT1_OFFSET     0x050000u /* region 0x69, 64 KiB             */
#define NOR_SLOT2_OFFSET     0x060000u /* region 0x6B, 64 KiB             */
#define NOR_SLOT3_OFFSET     0x070000u /* region 0x6A, 64 KiB             */
#define NOR_NK_OFFSET        0x080000u /* region 0x65, recovery/NK 1.5 MiB*/
#define NOR_NK_SIZE          0x180000u
#define NOR_TOTAL_SIZE       0x200000u /* region 10, 2 MiB                */
#define NOR_SLOT_SIZE        0x010000u

/* ------------------------------------------------------------------ */
/* Geometry / state                                                   */
/* ------------------------------------------------------------------ */

#define NOR_MAX_REGIONS      8      /* bootloader struct is 0x58 bytes  */
#define NOR_MAX_SECTORS      64     /* S29AL016 bottom boot has 35      */

typedef struct {
    uint32_t offset;
    uint32_t size;
} nor_sector_t;

typedef struct {
    /* Runtime uncached base. Set this before nor_flash_init() when the
     * NOR is mapped at a different virtual address (for example a
     * Windows CE VirtualCopy() result). 0 selects the board default
     * NOR_BASE. */
    uint32_t base;
    uint32_t regions[NOR_MAX_REGIONS];
    uint32_t region_count;
    uint32_t block_size[NOR_MAX_REGIONS];
    uint32_t block_count[NOR_MAX_REGIONS];
    uint32_t total_size;
    uint16_t command_set;   /* 1/3 = Intel, 2 = AMD/Fujitsu, 0x701 = AMD */
    uint8_t  bus_width;     /* bytes per bus access (2 on Zune 30)       */
    uint8_t  cfi_ok;
    uint16_t manufacturer_id;
    uint16_t device_id;
} nor_flash_t;

/* ------------------------------------------------------------------ */
/* API                                                                */
/* ------------------------------------------------------------------ */

/* Attach to a NOR mapping obtained at runtime (VirtualCopy, mmap, ...).
 * Call before nor_flash_init(); base must be the uncached VA. */
static NOR_FLASH_INLINE void nor_flash_attach(nor_flash_t *nor, uint32_t base)
{
    if (nor)
        nor->base = base;
}

#ifdef __cplusplus
extern "C" {
#endif

/* Program the WEIM CS0 registers with the EBoot values.
 * MUST NOT be called while executing from NOR (the next fetches will
 * use the new timing).  Call after EBoot has copied itself to SDRAM
 * or from a Rockbox init running from SDRAM. */
void nor_weim_init(void);

/* Reset the device to read-array mode and parse the CFI table.
 * Returns true when CFI was found and geometry is usable.
 * If nor->base is 0, the board default NOR_BASE is used; otherwise the
 * caller-supplied runtime mapping is used. */
bool nor_flash_init(nor_flash_t *nor);

/* Put the device back into read-array mode (AMD 0xF0 / Intel 0xFF). */
void nor_flash_reset(const nor_flash_t *nor);

/* Read raw bytes (no alignment requirement). */
void nor_flash_read(const nor_flash_t *nor, uint32_t offset,
                    void *dst, uint32_t len);

/* Read the manufacturer/device ID with the autoselect command. */
void nor_flash_read_id(nor_flash_t *nor);

/* Geometry helpers. */
uint32_t nor_sector_size(const nor_flash_t *nor, uint32_t offset);
uint32_t nor_sector_start(const nor_flash_t *nor, uint32_t offset);

/* Erase one sector. offset may point anywhere inside the sector. */
bool nor_flash_erase_sector(const nor_flash_t *nor, uint32_t offset);

/* Erase every sector touched by [offset, offset+len). */
bool nor_flash_erase_range(const nor_flash_t *nor, uint32_t offset,
                           uint32_t len);

/* Program bytes.  The destination must already be erased.  The driver
 * programs 16-bit words, verifies polled status and finally compares
 * the whole range. */
bool nor_flash_program(const nor_flash_t *nor, uint32_t offset,
                       const void *src, uint32_t len);

/* Compare a range against 0xFF (erased) or against a buffer. */
bool nor_flash_is_blank(const nor_flash_t *nor, uint32_t offset,
                        uint32_t len);
bool nor_flash_verify(const nor_flash_t *nor, uint32_t offset,
                      const void *src, uint32_t len);

/* Fill in the sector list; returns the number of sectors, or 0 when the
 * supplied array is too small. */
uint32_t nor_flash_sectors(const nor_flash_t *nor,
                           nor_sector_t *out, uint32_t max);

#ifdef __cplusplus
}
#endif

#endif /* NOR_FLASH_H */
