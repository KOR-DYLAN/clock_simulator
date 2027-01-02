// SPDX-License-Identifier: BSD-3-Clause
/*
 * Rate requests: each kind of clock has its own way to find a rate.
 *
 * Chips with more kinds of clocks have a ckc_rate.c of their own, which takes the place of this
 * file.
 */

#include "ckc_ctrl.h"
#include "ckc_osc.h"
#include "ckc_pll.h"
#include "ckc_target.h"

int ckc_target_determine_rate(enum ckc_node_id node_id, struct ckc_rate_request *request,
                              uint32_t flags)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    struct ckc_ctrl_choice choice;
    struct ckc_ctrl ctrl;
    int ret;

    if (clk == NULL) {
        ret = -ENOENT;
    } else if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_PLL) {
        ret = ckc_pll_clk_determine_rate(clk, request);
    } else if (ckc_clock_is_osc(clk)) {
        ret = ckc_osc_round_rate(clk, &request->rate);
        if (ret == 0) {
            request->best_parent_id = ckc_clock_get_parent(clk, 0);
            request->best_parent_rate = ckc_clock_get_source_rate(clk, 0);
        }
    } else {
        ret = ckc_ctrl_find_rate(clk, request->rate, flags, &ctrl, &choice);
        if (ret == 0) {
            request->rate = choice.rate;
            request->best_parent_id = ckc_clock_get_parent(clk, choice.sel);
            request->best_parent_rate = choice.src_rate;
        }
    }

    return ret;
}

int ckc_target_set_rate(enum ckc_node_id node_id, int64_t rate, uint32_t flags)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    struct ckc_ctrl_choice choice;
    struct ckc_ctrl ctrl;
    int ret;

    if (rate < 0) {
        ret = -ERANGE;
    } else if (clk == NULL) {
        ret = -ENOENT;
    } else if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_PLL) {
        ret = ckc_pll_clk_set_rate(clk, rate);
    } else if (ckc_clock_is_osc(clk)) {
        ret = ckc_osc_set_rate(clk, rate);
    } else {
        ret = ckc_ctrl_find_rate(clk, rate, flags, &ctrl, &choice);
        if (ret == 0) {
            ret = ckc_ctrl_change(clk, &ctrl, &choice);
        }
    }

    return ret;
}
