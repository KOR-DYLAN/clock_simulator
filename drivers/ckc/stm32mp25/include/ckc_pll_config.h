/* SPDX-License-Identifier: BSD-3-Clause */
/* STM32MP23/25 PLL settings. */

#ifndef CKC_PLL_CONFIG_H
#define CKC_PLL_CONFIG_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Fractional PLL, the same for all eight PLLs:
 *
 *   vco  = reference * (fbdiv + frac / 2^24) / refdiv     800 to 3200 MHz
 *   rate = vco / (postdiv1 * postdiv2)
 *
 * PLL1 has neither a fraction nor a spread spectrum: these fields have to be 0. The spread
 * spectrum needs frac 0. It moves the rate by spread * 0.1 % up and down, or down only, with
 * reference / refdiv / (128 * spread_div).
 */
struct ckc_fracpll_config {
    uint16_t pll_id;     /* set by the driver, ignored as an input */
    uint16_t fbdiv;      /* 16 to 640, with a fraction 20 to 320 */
    uint8_t refdiv;      /* 1 to 63 */
    uint8_t postdiv1;    /* 1 to 7 */
    uint8_t postdiv2;    /* 1 to 7 */
    bool spread_en;
    bool down_spread;    /* true: the rate only moves down */
    uint8_t spread;      /* 1 to 31 */
    uint8_t spread_div;  /* 2 to 15 */
    int64_t frac;        /* 0 to 2^24 - 1 */
};

union ckc_pll_config {
    struct ckc_fracpll_config fracpll;
};

#endif /* CKC_PLL_CONFIG_H */
