/* SPDX-License-Identifier: BSD-3-Clause */
/* SAMA7G5 PLL settings. */

#ifndef CKC_PLL_CONFIG_H
#define CKC_PLL_CONFIG_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Fractional PLL, the only model of this chip:
 *
 *   core = reference * (mul + frac / 2^22)     600 to 1000 MHz
 *   rate = core / div
 *
 * Spread spectrum lowers the ratio by up to 64 * spread_step * spread_nstep / 2^22 and brings it
 * back, one step per reference cycle. This may not take more than frac holds.
 */
struct ckc_fracpll_config {
    uint16_t pll_id;       /* set by the driver, ignored as an input */
    uint16_t mul;          /* 1 to 256 */
    uint16_t div;          /* 1 to 256 */
    bool spread_en;        /* only while the PLL runs */
    uint8_t spread_nstep;  /* number of steps */
    uint16_t spread_step;  /* size of a step, in 1 / 2^16 */
    int64_t frac;          /* 0 to 2^22 - 1 */
};

union ckc_pll_config {
    struct ckc_fracpll_config fracpll;
};

#endif /* CKC_PLL_CONFIG_H */
