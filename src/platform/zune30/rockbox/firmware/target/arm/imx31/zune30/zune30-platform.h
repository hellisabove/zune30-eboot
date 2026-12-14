/*
 * zune30-platform.h - Zune 30 (Keel) i.MX31 platform data
 *
 * Values extracted from nk.exe / EBoot-flat.bin.  See
 * docs/platform-tier0.md and src/platform/zune30/ for provenance.
 *
 * This header is intended for firmware/target/arm/imx31/zune30/.
 */

#ifndef ZUNE30_PLATFORM_H
#define ZUNE30_PLATFORM_H

#include "config.h"
#include "system.h"
#include "imx31l.h"

/* ------------------------------------------------------------------ */
/* Raw CCM values (offset 0x53F80000)                                 */
/* ------------------------------------------------------------------ */

#define ZUNE30_CCMR_VALUE       0x1D270E6Cu
#define ZUNE30_PDR0_VALUE       0xFF841E5Bu
#define ZUNE30_MPCTL_VALUE      0x00082407u
#define ZUNE30_UPCTL_VALUE      0x007C1822u
#define ZUNE30_SPCTL_VALUE      0x00021C01u
#define ZUNE30_COSR_RUN_VALUE   0x00000286u
#define ZUNE30_COSR_FINAL_VALUE 0x00000086u
#define ZUNE30_CGR0_VALUE       0x0030FCC0u
#define ZUNE30_CGR1_VALUE       0xC0C00C00u
#define ZUNE30_CGR2_VALUE       0xFFFFC300u

/* Read-modify-write on CCM+0x60 (PMCR1) */
#define ZUNE30_PMCR1_MASK       0x00001E00u
#define ZUNE30_PMCR1_VALUE      0x00001800u

/* ------------------------------------------------------------------ */
/* NOR / WEIM / IPU                                                   */
/* ------------------------------------------------------------------ */

#define ZUNE30_NOR_BASE         0xA0000000u
#define ZUNE30_NOR_RESET_VALUE  0xF0F0u

#define ZUNE30_WEIM_CSCR4_U     0x0000D843u
#define ZUNE30_WEIM_CSCR4_L     0x22252521u
#define ZUNE30_WEIM_CSCR4_A     0x22220A00u
#define ZUNE30_WEIM_CSCR0_U     0x00800F04u
#define ZUNE30_WEIM_CSCR0_L     0x28000D01u
#define ZUNE30_WEIM_CSCR0_A     0x00060080u

/* ------------------------------------------------------------------ */
/* GPIO defaults from nk.exe startup                                  */
/* ------------------------------------------------------------------ */

#define ZUNE30_GPIO1_GDIR       0x65600001u
#define ZUNE30_GPIO1_DR         0x61600000u
#define ZUNE30_GPIO2_GDIR       0x00011200u
#define ZUNE30_GPIO2_DR         0x00010000u
#define ZUNE30_GPIO3_GDIR       0x03F170EFu  /* final value, after late fix */
#define ZUNE30_GPIO3_DR         0x03210008u

/* ------------------------------------------------------------------ */
/* IOMUXC table                                                       */
/* ------------------------------------------------------------------ */

struct zune30_iomuxc_reg {
    uint16_t offset;    /* byte offset from IOMUXC_BASE_ADDR */
    uint32_t value;
};

extern const struct zune30_iomuxc_reg zune30_iomuxc_table[] INITDATA_ATTR;
extern const unsigned int zune30_iomuxc_table_count;

/* ------------------------------------------------------------------ */
/* Functions                                                          */
/* ------------------------------------------------------------------ */

/* Apply the packed IOMUXC table and GPIO defaults.  Safe to call from
 * normal Rockbox init after the MMU/clocks are up. */
void zune30_iomuxc_init(void);
void zune30_gpio_init(void);
void zune30_platform_init(void);

/* Cold-boot-only helpers.  Do not call these while running from SDRAM
 * with active drivers: they rewrite the PLL/divider/SDRAM controller. */
void zune30_ccm_apply(void);
#ifdef ZUNE30_COLD_BOOT
void zune30_esdctl_init(void);
#endif

#endif /* ZUNE30_PLATFORM_H */
