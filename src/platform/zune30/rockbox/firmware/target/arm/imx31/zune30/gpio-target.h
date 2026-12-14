/*
 * gpio-target.h - Zune 30 (Keel) GPIO event descriptions
 *
 * The PMIC interrupt and tuner RDS pins are not yet mapped.  Until Tier 1
 * reverse engineering pins them down, use no static GPIO event vectors so
 * gpio-imx31.c links cleanly.
 */
#ifndef GPIO_TARGET_H
#define GPIO_TARGET_H

#include "gpio-imx31.h"

/* No static GPIO events yet.  Set the appropriate USE_GPIOx_EVENTS bits and
 * add GPIO_EVENT_VECTOR entries once the Zune PMIC/tuner IRQ pins are known. */
#define GPIO_EVENT_MASK 0

#ifdef DEFINE_GPIO_VECTOR_TABLE
/* Empty vector table so gpio-imx31.c links with no static events. */
GPIO_VECTOR_TBL_START()
GPIO_VECTOR_TBL_END()
#endif

#endif /* GPIO_TARGET_H */
