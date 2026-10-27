/**
 * Example usage of the standalone i.MX31 NOR Flash Driver
 */

#include <stdio.h>
#include <stdint.h>
#include "nor_flash.h"

int run_nor_example(volatile uint16_t* nor_base) {
    printf("[*] Querying CFI Identification...\n");
    if (!nor_flash_query_cfi(nor_base)) {
        printf("[-] CFI query failed! Check bus width or chip select.\n");
        return -1;
    }
    printf("[+] CFI Chip detected successfully!\n");

    // Example 1: In-place single-word patch (1 -> 0 bit flip, no erase required)
    // EBoot signature error branch muzzle: 0xEBFF -> 0xCBFF at offset 0x249E6
    uint32_t patch_offset_halfword = 0x249E6 / 2;
    printf("[*] Performing in-place single-word patch at halfword 0x%X...\n", patch_offset_halfword);
    if (!nor_flash_program_word(nor_base, patch_offset_halfword, 0xCBFF)) {
        printf("[-] Failed to program word!\n");
        return -2;
    }
    printf("[+] In-place patch programmed and verified.\n");

    return 0;
}
