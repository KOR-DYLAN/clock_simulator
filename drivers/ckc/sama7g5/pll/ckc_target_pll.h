/* SPDX-License-Identifier: BSD-3-Clause */
/* SAMA7G5 PLL functions beyond ckc_pll.h: the output to a pin. */

#ifndef CKC_TARGET_PLL_H
#define CKC_TARGET_PLL_H

#include "ckc_clock.h"

/* Rate of a PLL before its output dividers; 0 while it is off */
int64_t ckc_pll_get_core_rate(const struct ckc_clock *clk);

/*
 * The functions below take the PLL_IO node.
 * Divisor of the pin output, and whether the pin gets a clock while the PLL runs
 */
void ckc_pll_get_io(const struct ckc_clock *clk, uint32_t *div, bool *enable);

/* The hardware can stop the pin alone only at divisor 1, so enable = false needs div = 1. */
int ckc_pll_set_io(const struct ckc_clock *clk, uint32_t div, bool enable);

#endif /* CKC_TARGET_PLL_H */
