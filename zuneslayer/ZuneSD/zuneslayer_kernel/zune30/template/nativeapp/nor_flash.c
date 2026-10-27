/**
 * Standalone Spansion/CFI NOR Flash Driver for Freescale i.MX31
 * Reverse engineered from Zune EBoot (FUN_8001cce8, FUN_8001c778, FUN_8001cac8)
 */

#include "nor_flash.h"

inline void nor_flash_cmd(volatile uint16_t* base, uint32_t offset_halfwords, uint16_t cmd) {
    base[offset_halfwords] = cmd;
}

bool nor_flash_query_cfi(volatile uint16_t* base) {
    // Enter CFI Query mode
    nor_flash_cmd(base, 0x55, NOR_CMD_CFI_QUERY);

    // Read 'QRY' signature
    bool found = false;
    if ((base[0x10] & 0xFF) == 'Q' &&
        (base[0x11] & 0xFF) == 'R' &&
        (base[0x12] & 0xFF) == 'Y') {
        found = true;
    } else if ((base[0x20] & 0xFF) == 'Q' &&
               (base[0x22] & 0xFF) == 'R' &&
               (base[0x24] & 0xFF) == 'Y') {
        found = true;
    }

    // Reset back to read array mode
    nor_flash_cmd(base, 0, NOR_CMD_RESET);
    return found;
}

bool nor_flash_erase_sector(volatile uint16_t* base, uint32_t sector_offset_bytes, uint32_t sector_size_bytes) {
    uint32_t sec_halfwords = sector_offset_bytes / 2;

    // AMD/Spansion Sector Erase Sequence from EBoot (0x8001C778)
    nor_flash_cmd(base, NOR_CMD_ADDR_555, NOR_CMD_AA);
    nor_flash_cmd(base, NOR_CMD_ADDR_2AA, NOR_CMD_55);
    nor_flash_cmd(base, NOR_CMD_ADDR_555, NOR_CMD_ERASE_SETUP);
    nor_flash_cmd(base, NOR_CMD_ADDR_555, NOR_CMD_AA);
    nor_flash_cmd(base, NOR_CMD_ADDR_2AA, NOR_CMD_55);
    nor_flash_cmd(base, sec_halfwords,   NOR_CMD_SECTOR_ERASE);

    // Poll for erase timer to start (DQ3 == 1)
    uint32_t timeout = 0;
    while ((base[sec_halfwords] & NOR_DQ3_ERASE_TIMER) == 0) {
        if (++timeout > 0x1000000) return false;
    }

    // Poll completion (DQ7 == 1) with DQ5 timeout check
    timeout = 0;
    while (1) {
        uint16_t status = base[sec_halfwords];
        if ((status & NOR_DQ7_DATA_POLL) != 0) {
            break; // Succeeded!
        }
        if ((status & NOR_DQ5_EXCEEDED_TIMING) != 0) {
            if ((base[sec_halfwords] & NOR_DQ7_DATA_POLL) != 0) break;
            nor_flash_cmd(base, 0, NOR_CMD_RESET);
            return false;
        }
        if (++timeout > 0x10000000) {
            nor_flash_cmd(base, 0, NOR_CMD_RESET);
            return false;
        }
    }

    // Reset to read mode
    nor_flash_cmd(base, 0, NOR_CMD_RESET);

    // Verify all words in sector are erased (0xFFFF)
    uint32_t count = sector_size_bytes / 2;
    for (uint32_t i = 0; i < count; i++) {
        if (base[sec_halfwords + i] != 0xFFFF) {
            return false;
        }
    }
    return true;
}

bool nor_flash_program_word(volatile uint16_t* base, uint32_t offset_halfwords, uint16_t val) {
    // AMD/Spansion Word Programming from EBoot (0x8001CAC8)
    nor_flash_cmd(base, NOR_CMD_ADDR_555, NOR_CMD_AA);
    nor_flash_cmd(base, NOR_CMD_ADDR_2AA, NOR_CMD_55);
    nor_flash_cmd(base, NOR_CMD_ADDR_555, NOR_CMD_PROGRAM_SETUP);
    base[offset_halfwords] = val;

    // Poll DQ7 / DQ5 for write completion
    uint32_t timeout = 0;
    while (base[offset_halfwords] != val) {
        if ((base[offset_halfwords] & NOR_DQ5_EXCEEDED_TIMING) != 0) {
            if (base[offset_halfwords] != val) {
                nor_flash_cmd(base, 0, NOR_CMD_RESET);
                return false;
            }
            break;
        }
        if (++timeout > 0x100000) {
            nor_flash_cmd(base, 0, NOR_CMD_RESET);
            return false;
        }
    }

    nor_flash_cmd(base, 0, NOR_CMD_RESET);
    return true;
}

bool nor_flash_program_buffer(volatile uint16_t* base, uint32_t target_offset_bytes, const uint8_t* data, uint32_t len) {
    const uint16_t* src = (const uint16_t*)data;
    uint32_t start_halfword = target_offset_bytes / 2;
    uint32_t word_count = len / 2;

    for (uint32_t i = 0; i < word_count; i++) {
        if (!nor_flash_program_word(base, start_halfword + i, src[i])) {
            return false;
        }
    }
    return true;
}

bool nor_flash_verify_buffer(volatile const uint16_t* base, uint32_t target_offset_bytes, const uint8_t* data, uint32_t len) {
    const uint16_t* src = (const uint16_t*)data;
    uint32_t start_halfword = target_offset_bytes / 2;
    uint32_t word_count = len / 2;

    for (uint32_t i = 0; i < word_count; i++) {
        if (base[start_halfword + i] != src[i]) {
            return false;
        }
    }
    return true;
}
