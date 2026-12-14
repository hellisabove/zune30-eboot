/*
 * ccm-zune30.c - Zune 30 (Keel) platform clock / SDRAM / bus init
 *
 * The sequences and values are copied from nk.exe startup (and are the same
 * as EBoot's startup):
 *
 *   AIPS1/AIPS2 access control
 *   SPBA peripheral-access config
 *   WEIM CS4 / IPU
 *   CCM CGR / COSR / CCMR / PDR0 / MPCTL / UPCTL / SPCTL
 *   NOR reset and WEIM CS0
 *   ESDCTL SDRAM init
 *
 * zune30_ccm_apply() and zune30_esdctl_init() are COLD-BOOT code.  Do not
 * call them from a Rockbox payload running from SDRAM with active drivers:
 * they rewrite the PLL/divider and SDRAM controller.
 */

#include "zune30-platform.h"

#define ZUNE30_SPBA_WAIT_LIMIT  1000000u

static void zune30_aips_init(void)
{
    volatile uint32_t *aips1 = (volatile uint32_t *)AIPS1_BASE_ADDR;
    volatile uint32_t *aips2 = (volatile uint32_t *)AIPS2_BASE_ADDR;
    volatile uint32_t *max   = (volatile uint32_t *)MAX_BASE_ADDR;
    unsigned int i;

    /* Clear the access-control/voltage fields first. */
    static const uint8_t aips_offsets[] = {
        0x24, 0x28, 0x2C, 0x40, 0x44, 0x48, 0x4C, 0x50
    };
    for (i = 0; i < sizeof(aips_offsets); i++) {
        aips1[aips_offsets[i] / 4] = 0;
        aips2[aips_offsets[i] / 4] = 0;
    }

    /* Master privilege / peripheral access control. */
    aips1[0x20 / 4] = 0x40000000u;
    aips2[0x20 / 4] = 0x40000000u;
    aips1[0x00 / 4] = 0x77777777u;
    aips1[0x04 / 4] = 0x77777777u;
    aips2[0x00 / 4] = 0x77777777u;
    aips2[0x04 / 4] = 0x77777777u;

    /* MAX/AXI block at 0x43F04000. */
    max[0x000 / 4] = 0x00302154u;
    max[0x100 / 4] = 0x00302154u;
    max[0x200 / 4] = 0x00302154u;
    max[0x300 / 4] = 0x00302154u;
    max[0x400 / 4] = 0x00302154u;
    max[0x010 / 4] = 0x00000010u;
    max[0x110 / 4] = 0x00000010u;
    max[0x210 / 4] = 0x00000010u;
    max[0x310 / 4] = 0x00000010u;
    max[0x410 / 4] = 0x00000010u;
    max[0x800 / 4] = 0x00000001u;
    max[0x900 / 4] = 0x00000001u;
    max[0xA00 / 4] = 0x00000001u;
    max[0xB00 / 4] = 0x00000001u;
    max[0xC00 / 4] = 0x00000001u;
    max[0xD00 / 4] = 0x00000001u;
}

static void zune30_spba_init(void)
{
    volatile uint32_t *spba = (volatile uint32_t *)SPBA_CTRL_BASE_ADDR;
    unsigned int i;

    for (i = 0; i < 15; i++) {
        unsigned int timeout = ZUNE30_SPBA_WAIT_LIMIT;
        spba[i] = 0x00000007u;
        while (spba[i] != 0xC0010007u && --timeout != 0)
            ;
    }
}

static void zune30_weim_ipu_init(void)
{
    volatile uint32_t *weim = (volatile uint32_t *)WEIM_BASE_ADDR;
    volatile uint32_t *ipu  = (volatile uint32_t *)IPU_CTRL_BASE_ADDR;

    weim[0x40 / 4] = ZUNE30_WEIM_CSCR4_U;
    weim[0x44 / 4] = ZUNE30_WEIM_CSCR4_L;
    weim[0x48 / 4] = ZUNE30_WEIM_CSCR4_A;
    ipu[0] = 0x00000040u;
}

static void zune30_ccm_regs(void)
{
    /* CGR first, as nk.exe does. */
    CCM_CGR0 = ZUNE30_CGR0_VALUE;
    CCM_CGR1 = ZUNE30_CGR1_VALUE;
    CCM_CGR2 = ZUNE30_CGR2_VALUE;

    /* PMCR1 read-modify-write. */
    {
        volatile uint32_t *pmcr1 =
            (volatile uint32_t *)(CCM_BASE_ADDR + 0x60);
        uint32_t v = *pmcr1;
        v = (v & ~ZUNE30_PMCR1_MASK) | ZUNE30_PMCR1_VALUE;
        *pmcr1 = v;
    }

    /* RCSR: enable FPM if it is not already. */
    if ((CCM_RCSR & 0x10u) == 0)
        CCM_RCSR |= 0x10u;

    CCM_COSR  = ZUNE30_COSR_RUN_VALUE;
    CCM_CCMR  = ZUNE30_CCMR_VALUE;
    CCM_SPCTL = ZUNE30_SPCTL_VALUE;
    CCM_UPCTL = ZUNE30_UPCTL_VALUE;
    CCM_PDR0  = ZUNE30_PDR0_VALUE;
    CCM_MPCTL = ZUNE30_MPCTL_VALUE;
}

void INIT_ATTR zune30_ccm_apply(void)
{
    volatile uint32_t *weim = (volatile uint32_t *)WEIM_BASE_ADDR;

    zune30_aips_init();
    zune30_spba_init();
    zune30_weim_ipu_init();
    zune30_ccm_regs();

    /* Reset the NOR to read-array mode, then program WEIM CS0. */
    *(volatile uint16_t *)ZUNE30_NOR_BASE = ZUNE30_NOR_RESET_VALUE;
    weim[0x00 / 4] = ZUNE30_WEIM_CSCR0_U;
    weim[0x04 / 4] = ZUNE30_WEIM_CSCR0_L;
    weim[0x08 / 4] = ZUNE30_WEIM_CSCR0_A;
    weim[0x60 / 4] = 0x00000000u;

    /* Match the late COSR value from the kernel. */
    CCM_COSR = ZUNE30_COSR_FINAL_VALUE;
}

#ifdef ZUNE30_COLD_BOOT
void INIT_ATTR zune30_esdctl_init(void)
{
    volatile uint32_t *esd = (volatile uint32_t *)ESDCTL_BASE;
    volatile uint32_t *sdram = (volatile uint32_t *)0x80000000u;
    unsigned int i;

    esd[ESDCTL_ESDCFG0 / 4] = 0x0079E72Fu;
    esd[ESDCTL_ESDMISC / 4] = 0x00000000u;

    for (i = 0; i < 0x500; i++)
        ;

    esd[ESDCTL_ESDCTL0 / 4] = 0x92100000u;  /* precharge */
    *(volatile uint32_t *)(0x80000000u + 0xF00) = 0;

    esd[ESDCTL_ESDCTL0 / 4] = 0xA2100000u;  /* auto-refresh */
    sdram[0] = 0;
    sdram[0] = 0;

    esd[ESDCTL_ESDCTL0 / 4] = 0xB2100000u;  /* load mode register */
    *(volatile uint8_t *)(0x80000000u + 0x33) = 0;
    *(volatile uint8_t *)0x81000000u = 0;

    esd[ESDCTL_ESDCTL0 / 4] = 0x82126C80u;  /* normal operation */
}
#endif /* ZUNE30_COLD_BOOT */

void zune30_platform_init(void)
{
    zune30_iomuxc_init();
    zune30_gpio_init();
}
