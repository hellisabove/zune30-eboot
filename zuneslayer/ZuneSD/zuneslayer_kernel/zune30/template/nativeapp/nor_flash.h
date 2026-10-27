#ifndef NOR_FLASH_IMX31_H
#define NOR_FLASH_IMX31_H

/**
 * Standalone Spansion/CFI NOR Flash Driver for Freescale i.MX31 (Zune 30 "Keel")
 * Reverse engineered from Zune EBoot (FUN_8001cce8, FUN_8001c778, FUN_8001cac8)
 *
 * Hardware Interface:
 *   Base Address: 0xA0000000 (WEIM CS0)
 *   Bus Width:    16-bit
 *   Sector 0:     0x00000000 - 0x0003FFFF (256 KB, EBoot bootloader)
 */

#include <stdint.h>
#include <stdbool.h>

#define IMX31_PHYSICAL_NOR_BASE   0xA0000000  // i.MX31 CS0 (WEIM NOR Flash)
#define NOR_SECTOR_SIZE_256KB     0x00040000  // 256 KB (Sector 0)

// Spansion / CFI Command Offsets & Codes (16-bit halfword offsets)
#define NOR_CMD_ADDR_555          0x555
#define NOR_CMD_ADDR_2AA          0x2AA
#define NOR_CMD_AA               0x00AA
#define NOR_CMD_55               0x0055
#define NOR_CMD_ERASE_SETUP      0x0080
#define NOR_CMD_PROGRAM_SETUP    0x00A0
#define NOR_CMD_SECTOR_ERASE     0x0030
#define NOR_CMD_RESET            0x00F0
#define NOR_CMD_CFI_QUERY        0x0098

// Status register bitmasks (DQ polling)
#define NOR_DQ7_DATA_POLL        (1 << 7)
#define NOR_DQ5_EXCEEDED_TIMING  (1 << 5)
#define NOR_DQ3_ERASE_TIMER      (1 << 3)

#ifdef __cplusplus
extern "C" {
#endif

/** Write a 16-bit command to flash at offset (in halfwords) */
void nor_flash_cmd(volatile uint16_t* base, uint32_t offset_halfwords, uint16_t cmd);

/** Query CFI identification string ('QRY') */
bool nor_flash_query_cfi(volatile uint16_t* base);

/** Erase a single sector (e.g. Sector 0) and verify it reads 0xFFFF */
bool nor_flash_erase_sector(volatile uint16_t* base, uint32_t sector_offset_bytes, uint32_t sector_size_bytes);

/** Program a single 16-bit word without whole-sector erase (pure 1 -> 0 bit transitions) */
bool nor_flash_program_word(volatile uint16_t* base, uint32_t offset_halfwords, uint16_t val);

/** Program a contiguous buffer of bytes into flash */
bool nor_flash_program_buffer(volatile uint16_t* base, uint32_t target_offset_bytes, const uint8_t* data, uint32_t len);

/** Verify that flash contents match buffer byte-for-byte */
bool nor_flash_verify_buffer(volatile const uint16_t* base, uint32_t target_offset_bytes, const uint8_t* data, uint32_t len);

#ifdef __cplusplus
}
#endif

#endif // NOR_FLASH_IMX31_H
