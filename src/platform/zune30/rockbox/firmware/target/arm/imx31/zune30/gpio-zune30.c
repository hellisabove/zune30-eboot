/*
 * gpio-zune30.c - Zune 30 (Keel) GPIO defaults
 *
 * Values extracted from nk.exe startup:
 *   GPIO1 GDIR=0x65600001 DR=0x61600000
 *   GPIO2 GDIR=0x00011200 DR=0x00010000
 *   GPIO3 GDIR=0x03F1F0EB -> later 0x03F170EF, DR=0x03210008
 *   later: GPIO1_DR &= ~(1 << 24)
 */

#include "zune30-platform.h"

void INIT_ATTR zune30_gpio_init(void)
{
    GPIO1_GDIR = ZUNE30_GPIO1_GDIR;
    GPIO1_DR   = ZUNE30_GPIO1_DR;

    GPIO2_GDIR = ZUNE30_GPIO2_GDIR;
    GPIO2_DR   = ZUNE30_GPIO2_DR;

    GPIO3_GDIR = ZUNE30_GPIO3_GDIR;
    GPIO3_DR   = ZUNE30_GPIO3_DR;

    /* The kernel clears this bit after the SDRAM init. */
    bitclr32(&GPIO1_DR, 1u << 24);
}
