/*
 * nor_flash.c - standalone CFI NOR flash driver for the Zune 30 (Keel)
 *
 * Hardware: Freescale i.MX31 WEIM CS0 -> 16-bit Spansion S29AL016-class
 * NOR (2 MiB, 1M x 16, boot-sector, 3.0/3.3 V).
 *
 * Every command sequence below is the sequence the Microsoft EBoot uses:
 *   AMD/Spansion (command set 2, the part fitted to the Zune 30):
 *     reset          0xF0
 *     CFI query      0x98 @ word 0x55      (EBoot uses 0x5555; both hit
 *                                          the command decoder on this part)
 *     unlock         0xAA @ 0x555, 0x55 @ 0x2AA
 *     program        0xA0 @ 0x555, then data
 *     erase setup    0x80 @ 0x555, unlock, 0x30 @ sector
 *   Intel (command set 1/3, included for completeness):
 *     program        0x40, data, 0x70 status
 *     erase          0x50, 0x20 @ sector, 0xD0 @ sector
 *
 * EBoot verification after programming: it programs word by word, polls
 * DQ5/DQ7, then reads the whole range back and compares it.  This driver
 * does the same.
 *
 * Reversed addresses (EBoot flat image = file offset + 0x88040000):
 *   CFI probe        0x8805CCE8   file 0x1CCE8
 *   CFI read helper  0x8805C530   file 0x1C530
 *   command write    0x8805C5E8   file 0x1C5E8
 *   AMD erase        0x8805C778   file 0x1C778
 *   AMD program      0x8805CAC8   file 0x1CAC8
 *   range erase      0x8805D010   file 0x1D010
 *   range program    0x8805D258   file 0x1D258
 *   flash update     0x880661CC   file 0x261CC
 *
 * Physical (pre-MMU) EBoot addresses are the file offsets + 0xA0000000
 * while executing XIP from NOR, and + 0x80040000 after the SDRAM copy.
 */

#include "nor_flash.h"

#if defined(_MSC_VER) && (defined(_M_IX86) || defined(_M_X64))
#include <intrin.h>
#endif

/* ------------------------------------------------------------------ */
/* Tunables                                                           */
/* ------------------------------------------------------------------ */

#ifndef NOR_POLL_LIMIT
/* Rough loop-count timeouts.  A 64 KiB sector erase can take ~1 s;
 * replace this with a hardware timer in a production port. */
#define NOR_POLL_LIMIT  0x10000000u
#endif

#define NOR_CMD_TIMEOUT 10000u

/* AMD command set */
#define AMD_UNLOCK1_ADDR  0x0555u
#define AMD_UNLOCK2_ADDR  0x02AAu
#define AMD_CMD_RESET     0x00F0u
#define AMD_CMD_CFI       0x0098u
#define AMD_CMD_AUTOSEL   0x0090u
#define AMD_CMD_PROGRAM   0x00A0u
#define AMD_CMD_ERASE     0x0080u
#define AMD_CMD_ERASE_OK  0x0030u

/* Intel command set */
#define INTEL_CMD_READ    0x00FFu
#define INTEL_CMD_RESET   0x00FFu
#define INTEL_CMD_PROGRAM 0x0040u
#define INTEL_CMD_STATUS  0x0070u
#define INTEL_CMD_CLRSTS  0x0050u
#define INTEL_CMD_ERASE   0x0020u
#define INTEL_CMD_CONFIRM 0x00D0u

/* Status bits (both command sets) */
#define NOR_DQ7  0x0080u
#define NOR_DQ6  0x0040u
#define NOR_DQ5  0x0020u
#define NOR_DQ3  0x0008u

/* CFI offsets, in "device word" units (word 0 == byte offset 0) */
#define CFI_QRY          0x10u
#define CFI_PRI_CMDSET   0x13u
#define CFI_DEV_SIZE     0x27u
#define CFI_INTERFACE    0x28u
#define CFI_MAX_WRITE    0x2Au
#define CFI_NUM_REGIONS  0x2Cu
#define CFI_REGION_INFO  0x2Du

/* ------------------------------------------------------------------ */
/* Low-level access                                                    */
/* ------------------------------------------------------------------ */

static NOR_FLASH_INLINE uint16_t nor_rd16(uint32_t base, uint32_t byte_off)
{
    return *(volatile uint16_t *)(uintptr_t)(base + byte_off);
}

static NOR_FLASH_INLINE void nor_wr16(uint32_t base, uint32_t byte_off, uint16_t val)
{
    *(volatile uint16_t *)(uintptr_t)(base + byte_off) = val;
}

/* Command address is a NOR word address, exactly like the EBoot helper
 * FUN_8805C5E8(base, addr, cmd, 2, 2). */
static NOR_FLASH_INLINE void nor_cmd(uint32_t base, uint32_t word_addr, uint16_t cmd)
{
    nor_wr16(base, word_addr << 1, cmd);
}

static NOR_FLASH_INLINE void nor_barrier(void)
{
#if defined(__GNUC__) && defined(__arm__)
    /* ARM1136: drain the write buffer (CP15 c7, c10, 5). */
    __asm__ __volatile__("mcr p15, 0, %0, c7, c10, 5" : : "r"(0) : "memory");
#elif defined(_MSC_VER) && (defined(_M_IX86) || defined(_M_X64))
    /* MSVC x86/x64 compiler barrier. */
    _ReadWriteBarrier();
#elif defined(_MSC_VER)
    /* MSVC/Windows CE ARM build (the zuneslayer native app).  VS2008's
     * ARM compiler does not provide <intrin.h> or _ReadWriteBarrier().
     * A volatile access is a conservative compiler barrier; all MMIO
     * accesses in this driver are volatile.  The original EBoot does not
     * issue an explicit drain here either. */
    { volatile uint32_t barrier = 0; (void)barrier; }
#else
    __asm__ __volatile__("" : : : "memory");
#endif
}

static void nor_short_delay(void)
{
    volatile uint32_t i;
    /* Conservative reset/read-array recovery delay.  A hardware timer is
     * preferable in a production port; this is only a few microseconds. */
    for (i = 0; i < 1024; i++)
        ;
}

/* ------------------------------------------------------------------ */
/* WEIM                                                               */
/* ------------------------------------------------------------------ */

void nor_weim_init(void)
{
    volatile uint32_t *weim = (volatile uint32_t *)(uintptr_t)NOR_WEIM_BASE;

    /* Same order and values as EBoot file offsets 0x21F8..0x2210. */
    weim[0] = NOR_WEIM_CSCR0_U;   /* CSCR0 U: timing/burst config */
    weim[1] = NOR_WEIM_CSCR0_L;   /* CSCR0 L: DSZ=101 -> 16-bit, CSEN=1 */
    weim[2] = NOR_WEIM_CSCR0_A;   /* CSCR0 A: extended address */
    nor_barrier();
}

/* ------------------------------------------------------------------ */
/* CFI                                                                */
/* ------------------------------------------------------------------ */

static uint8_t cfi_byte(uint32_t base, uint32_t word_off)
{
    return (uint8_t)(nor_rd16(base, word_off << 1) & 0xFFu);
}

static uint32_t cfi_dword(uint32_t base, uint32_t word_off)
{
    return (uint32_t)cfi_byte(base, word_off) |
           ((uint32_t)cfi_byte(base, word_off + 1) << 8) |
           ((uint32_t)cfi_byte(base, word_off + 2) << 16) |
           ((uint32_t)cfi_byte(base, word_off + 3) << 24);
}

static bool cfi_check(uint32_t base)
{
    return cfi_byte(base, CFI_QRY + 0) == 'Q' &&
           cfi_byte(base, CFI_QRY + 1) == 'R' &&
           cfi_byte(base, CFI_QRY + 2) == 'Y';
}

static bool cfi_probe(uint32_t base)
{
    /* Datasheet CFI Query command: 0x98 at word address 0x55.
     * EBoot uses word address 0x5555; both hit the command decoder on
     * the S29AL016, so keep it as a fallback. */
    nor_cmd(base, 0x0055u, AMD_CMD_CFI);
    nor_barrier();
    if (cfi_check(base))
        return true;

    nor_cmd(base, 0x5555u, AMD_CMD_CFI);
    nor_barrier();
    return cfi_check(base);
}

static bool nor_is_intel(const nor_flash_t *nor)
{
    return nor && (nor->command_set == 1 || nor->command_set == 3);
}

void nor_flash_reset(const nor_flash_t *nor)
{
    /* 0xF0 = AMD/Spansion reset/read-array, 0xFF = Intel reset. */
    if (!nor)
        return;
    nor_cmd(nor->base, 0,
            nor_is_intel(nor) ? INTEL_CMD_RESET : AMD_CMD_RESET);
    nor_barrier();
    nor_short_delay();
}

bool nor_flash_init(nor_flash_t *nor)
{
    uint32_t i;
    uint8_t nregions;
    uint8_t dev_size;

    if (!nor)
        return false;
    if (nor->base == 0)
        nor->base = NOR_BASE;

    for (i = 0; i < NOR_MAX_REGIONS; i++)
        nor->regions[i] = 0;
    nor->region_count = 0;
    nor->total_size = 0;
    nor->command_set = 0;
    nor->bus_width = 2;          /* Zune 30: 16-bit NOR on a 16-bit bus */
    nor->cfi_ok = 0;
    nor->manufacturer_id = 0;
    nor->device_id = 0;
    for (i = 0; i < NOR_MAX_REGIONS; i++) {
        nor->block_size[i] = 0;
        nor->block_count[i] = 0;
    }

    /* Put both command sets back into read-array mode before probing. */
    nor_cmd(nor->base, 0, AMD_CMD_RESET);
    nor_cmd(nor->base, 0, INTEL_CMD_RESET);
    nor_barrier();
    nor_short_delay();

    if (!cfi_probe(nor->base)) {
        nor_cmd(nor->base, 0, AMD_CMD_RESET);
        nor_cmd(nor->base, 0, INTEL_CMD_RESET);
        nor_barrier();
        return false;
    }

    nor->command_set = (uint16_t)cfi_byte(nor->base, CFI_PRI_CMDSET);
    dev_size = cfi_byte(nor->base, CFI_DEV_SIZE);
    if (dev_size < 16 || dev_size > 24) {
        nor_flash_reset(nor);
        return false;
    }
    nor->total_size = 1u << dev_size;

    nregions = cfi_byte(nor->base, CFI_NUM_REGIONS);
    if (nregions == 0 || nregions > NOR_MAX_REGIONS) {
        nor_flash_reset(nor);
        return false;
    }

    {
        uint32_t base = 0;
        for (i = 0; i < nregions; i++) {
            uint32_t info = cfi_dword(nor->base,
                                      CFI_REGION_INFO + (i * 4u));
            uint32_t size = ((info >> 16) & 0xFFFFu) << 8; /* Z * 256 */
            uint32_t count = (info & 0xFFFFu) + 1u;

            if (size == 0 || count == 0)
                break;
            if (base + (size * count) > nor->total_size)
                break;

            nor->block_size[i] = size;
            nor->block_count[i] = count;
            nor->regions[i] = base;
            base += size * count;
            nor->region_count++;
        }
    }

    nor_flash_reset(nor);

    if (nor->region_count == 0)
        return false;

    nor->cfi_ok = 1;
    return true;
}

void nor_flash_read_id(nor_flash_t *nor)
{
    if (!nor)
        return;

    if (nor_is_intel(nor)) {
        /* Intel: 0x90 at any address, no unlock sequence. */
        nor_cmd(nor->base, 0, AMD_CMD_AUTOSEL);
    } else {
        /* AMD autoselect: unlock, then 0x90; read offsets 0 and 1. */
        nor_cmd(nor->base, AMD_UNLOCK1_ADDR, 0x00AAu);
        nor_cmd(nor->base, AMD_UNLOCK2_ADDR, 0x0055u);
        nor_cmd(nor->base, AMD_UNLOCK1_ADDR, AMD_CMD_AUTOSEL);
    }
    nor_barrier();

    nor->manufacturer_id = nor_rd16(nor->base, 0x0000);
    nor->device_id = nor_rd16(nor->base, 0x0002);

    nor_flash_reset(nor);
}

/* ------------------------------------------------------------------ */
/* Geometry                                                           */
/* ------------------------------------------------------------------ */

uint32_t nor_sector_size(const nor_flash_t *nor, uint32_t offset)
{
    uint32_t i;

    if (!nor || !nor->cfi_ok)
        return 0;
    if (offset >= nor->total_size)
        return 0;

    for (i = 0; i < nor->region_count; i++) {
        uint32_t span = nor->block_size[i] * nor->block_count[i];
        if (offset < nor->regions[i] + span)
            return nor->block_size[i];
    }
    return 0;
}

uint32_t nor_sector_start(const nor_flash_t *nor, uint32_t offset)
{
    uint32_t size;

    if (!nor || !nor->cfi_ok)
        return 0;

    size = nor_sector_size(nor, offset);
    if (size == 0)
        return 0;

    return offset - (offset % size);
}

uint32_t nor_flash_sectors(const nor_flash_t *nor,
                           nor_sector_t *out, uint32_t max)
{
    uint32_t i, j, n = 0;

    if (!nor || !nor->cfi_ok || !out)
        return 0;

    for (i = 0; i < nor->region_count; i++) {
        for (j = 0; j < nor->block_count[i]; j++) {
            if (n >= max)
                return 0;
            out[n].offset = nor->regions[i] + (j * nor->block_size[i]);
            out[n].size = nor->block_size[i];
            n++;
        }
    }
    return n;
}

/* ------------------------------------------------------------------ */
/* Read / verify                                                      */
/* ------------------------------------------------------------------ */

void nor_flash_read(const nor_flash_t *nor, uint32_t offset,
                    void *dst, uint32_t len)
{
    uint8_t *out = (uint8_t *)dst;
    uint32_t i = 0;
    uint32_t base;

    if (!nor || !out || !len)
        return;
    base = nor->base;

    /* 16-bit aligned body */
    while (i < len && ((offset + i) & 1u)) {
        uint16_t v = nor_rd16(base, (offset + i) & ~1u);
        out[i] = ((offset + i) & 1u) ? (uint8_t)(v >> 8) : (uint8_t)v;
        i++;
    }
    while ((i + 1) < len) {
        uint16_t v = nor_rd16(base, offset + i);
        out[i] = (uint8_t)v;
        out[i + 1] = (uint8_t)(v >> 8);
        i += 2;
    }
    if (i < len) {
        uint16_t v = nor_rd16(base, offset + i);
        out[i] = (uint8_t)v;
    }
}

bool nor_flash_verify(const nor_flash_t *nor, uint32_t offset,
                      const void *src, uint32_t len)
{
    const uint8_t *in = (const uint8_t *)src;
    uint8_t buf[64];
    uint32_t chunk;

    if (!in)
        return false;

    while (len) {
        uint32_t i;
        chunk = len > sizeof(buf) ? sizeof(buf) : len;
        nor_flash_read(nor, offset, buf, chunk);
        for (i = 0; i < chunk; i++) {
            if (buf[i] != in[i])
                return false;
        }
        offset += chunk;
        in += chunk;
        len -= chunk;
    }
    return true;
}

bool nor_flash_is_blank(const nor_flash_t *nor, uint32_t offset,
                        uint32_t len)
{
    uint8_t buf[64];
    uint32_t chunk;

    while (len) {
        uint32_t i;
        chunk = len > sizeof(buf) ? sizeof(buf) : len;
        nor_flash_read(nor, offset, buf, chunk);
        for (i = 0; i < chunk; i++) {
            if (buf[i] != 0xFFu)
                return false;
        }
        offset += chunk;
        len -= chunk;
    }
    return true;
}

/* ------------------------------------------------------------------ */
/* Polling helpers                                                    */
/* ------------------------------------------------------------------ */

static bool amd_wait_erase(uint32_t base, uint32_t byte_off)
{
    uint32_t i;
    uint16_t v;

    for (i = 0; i < NOR_POLL_LIMIT; i++) {
        v = nor_rd16(base, byte_off);
        if ((v & NOR_DQ7) == NOR_DQ7)
            return true;
        if (v & NOR_DQ5) {
            /* Time-out: re-read to resolve DQ7. */
            v = nor_rd16(base, byte_off);
            return (v & NOR_DQ7) == NOR_DQ7;
        }
    }
    return false;
}

static bool amd_program_word(uint32_t base, uint32_t byte_off,
                             uint16_t data)
{
    uint32_t i;
    uint16_t v;

    nor_cmd(base, AMD_UNLOCK1_ADDR, 0x00AAu);
    nor_cmd(base, AMD_UNLOCK2_ADDR, 0x0055u);
    nor_cmd(base, AMD_UNLOCK1_ADDR, AMD_CMD_PROGRAM);
    nor_wr16(base, byte_off, data);
    nor_barrier();

    for (i = 0; i < NOR_POLL_LIMIT; i++) {
        v = nor_rd16(base, byte_off);
        if (v == data)
            return true;
        if ((v & NOR_DQ5) && ((v & NOR_DQ7) != (data & NOR_DQ7)))
            return false;
    }
    return false;
}

static bool intel_program_word(uint32_t base, uint32_t byte_off,
                               uint16_t data)
{
    uint32_t i;
    uint16_t v;

    nor_cmd(base, 0, INTEL_CMD_CLRSTS);
    nor_cmd(base, 0, INTEL_CMD_PROGRAM);
    nor_wr16(base, byte_off, data);
    nor_cmd(base, 0, INTEL_CMD_STATUS);
    nor_barrier();

    for (i = 0; i < NOR_POLL_LIMIT; i++) {
        v = nor_rd16(base, byte_off);
        if ((v & NOR_DQ5) == 0 && ((v & NOR_DQ7) == (data & NOR_DQ7)))
            return true;
        if ((v & NOR_DQ5) && ((v & NOR_DQ7) != (data & NOR_DQ7)))
            return false;
    }
    return false;
}

static bool is_amd(const nor_flash_t *nor)
{
    return nor->command_set == 2 || nor->command_set == 0x0701;
}

/* ------------------------------------------------------------------ */
/* Erase                                                              */
/* ------------------------------------------------------------------ */

static bool amd_erase_sector(uint32_t base, uint32_t sector_off)
{
    nor_cmd(base, AMD_UNLOCK1_ADDR, 0x00AAu);
    nor_cmd(base, AMD_UNLOCK2_ADDR, 0x0055u);
    nor_cmd(base, AMD_UNLOCK1_ADDR, AMD_CMD_ERASE);
    nor_cmd(base, AMD_UNLOCK1_ADDR, 0x00AAu);
    nor_cmd(base, AMD_UNLOCK2_ADDR, 0x0055u);
    nor_cmd(base, sector_off >> 1, AMD_CMD_ERASE_OK);
    nor_barrier();

    return amd_wait_erase(base, sector_off);
}

static bool intel_erase_sector(uint32_t base, uint32_t sector_off)
{
    uint32_t i;
    uint16_t v;

    nor_cmd(base, 0, INTEL_CMD_CLRSTS);
    nor_cmd(base, 0, INTEL_CMD_ERASE);
    nor_cmd(base, sector_off >> 1, INTEL_CMD_CONFIRM);
    nor_barrier();

    for (i = 0; i < NOR_POLL_LIMIT; i++) {
        v = nor_rd16(base, sector_off);
        if ((v & NOR_DQ7) == NOR_DQ7 && (v & NOR_DQ5) == 0)
            return true;
        if (v & NOR_DQ5)
            return false;
    }
    return false;
}

bool nor_flash_erase_sector(const nor_flash_t *nor, uint32_t offset)
{
    uint32_t start;
    bool ok;

    if (!nor || !nor->cfi_ok)
        return false;

    if (nor_sector_size(nor, offset) == 0)
        return false;
    start = nor_sector_start(nor, offset);

    if (is_amd(nor))
        ok = amd_erase_sector(nor->base, start);
    else if (nor_is_intel(nor))
        ok = intel_erase_sector(nor->base, start);
    else
        return false;

    if (ok)
        ok = nor_flash_is_blank(nor, start,
                                nor_sector_size(nor, start));
    nor_flash_reset(nor);
    return ok;
}

bool nor_flash_erase_range(const nor_flash_t *nor, uint32_t offset,
                           uint32_t len)
{
    if (!nor || !nor->cfi_ok || len == 0)
        return false;
    if (offset + len < offset)
        return false;
    if (offset + len > nor->total_size)
        return false;

    while (len) {
        uint32_t start = nor_sector_start(nor, offset);
        uint32_t size = nor_sector_size(nor, offset);
        uint32_t done;

        if (size == 0)
            return false;
        if (!nor_flash_erase_sector(nor, start))
            return false;

        done = (start + size) - offset;
        if (done >= len)
            break;
        offset += done;
        len -= done;
    }
    return true;
}

/* ------------------------------------------------------------------ */
/* Program                                                            */
/* ------------------------------------------------------------------ */

bool nor_flash_program(const nor_flash_t *nor, uint32_t offset,
                       const void *src, uint32_t len)
{
    const uint8_t *in = (const uint8_t *)src;
    uint32_t i = 0;

    if (!nor || !nor->cfi_ok || !in || len == 0)
        return false;
    if (offset + len < offset)
        return false;
    if (offset + len > nor->total_size)
        return false;
    if (!is_amd(nor) && !nor_is_intel(nor))
        return false;

    while (i < len) {
        uint32_t abs = offset + i;
        uint32_t word_off = abs & ~1u;
        uint16_t word = 0xFFFFu;
        bool ok;

        if ((abs & 1u) == 0) {
            word = (uint16_t)in[i];
            if ((i + 1) < len) {
                word |= (uint16_t)((uint16_t)in[i + 1] << 8);
                i += 2;
            } else {
                word |= 0xFF00u;
                i += 1;
            }
        } else {
            /* Odd start: low byte must stay erased (0xFF). */
            word = ((uint16_t)in[i] << 8) | 0x00FFu;
            i += 1;
        }

        ok = is_amd(nor)
                 ? amd_program_word(nor->base, word_off, word)
                 : intel_program_word(nor->base, word_off, word);
        if (!ok) {
            nor_flash_reset(nor);
            return false;
        }
    }

    nor_flash_reset(nor);
    return nor_flash_verify(nor, offset, src, len);
}
