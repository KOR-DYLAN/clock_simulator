/* SPDX-License-Identifier: BSD-3-Clause */
/* Operations on a CKC_CLK_TYPE_PLL node; <chipset>/pll/ckc_target_pll.c */

#ifndef CKC_PLL_H
#define CKC_PLL_H

#include "ckc_clock.h"

/* Replace request->rate with the closest rate the PLL can produce; writes nothing */
int ckc_pll_clk_determine_rate(const struct ckc_clock *clk, struct ckc_rate_request *request);
int ckc_pll_clk_set_rate(const struct ckc_clock *clk, int64_t rate);

/* Output rate in Hz with the bypass and enable state taken into account */
int64_t ckc_pll_clk_get_rate(const struct ckc_clock *clk);
void ckc_pll_clk_get_rate_range(const struct ckc_clock *clk, int64_t *min_rate, int64_t *max_rate);

int ckc_pll_clk_set_config(const struct ckc_clock *clk, const union ckc_pll_config *config);
void ckc_pll_clk_get_config(const struct ckc_clock *clk, union ckc_pll_config *config);

/* mod_rate is in 0.001 % */
int ckc_pll_clk_set_sscg(const struct ckc_clock *clk, uint32_t mod_rate, uint32_t sel_pf);

int ckc_pll_clk_set_enable(const struct ckc_clock *clk, bool enable);
bool ckc_pll_clk_get_enable(const struct ckc_clock *clk);

#endif /* CKC_PLL_H */
