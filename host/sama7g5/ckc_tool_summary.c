// SPDX-License-Identifier: BSD-3-Clause
/* SAMA7G5 register fields of the clock tree listing. */

#include "ckc_target.h"
#include "ckc_tool_summary.h"

/* TD_SLCK is in a block of its own and feeds the PMC, so it is a root like the oscillators. */
bool ckc_target_summary_is_root(const struct ckc_clock *clk, enum ckc_sfr_block_id block_id)
{
    return !ckc_summary_is_in_block(clk, block_id);
}

static void ckc_summary_add_pll(struct ckc_summary_line *line, enum ckc_node_id node_id)
{
    union ckc_pll_config cfg;

    if (ckc_pll_get_config(node_id, &cfg)) {
        return;
    }

    ckc_summary_add_dec(line, ", mul: ", cfg.fracpll.mul, 3);
    ckc_summary_add_dec(line, ", frac: ", cfg.fracpll.frac, 7);
    ckc_summary_add_dec(line, ", divider : ", cfg.fracpll.div, 0);
    ckc_summary_add_dec(line, ", spread: ", cfg.fracpll.spread_en, 0);
}

void ckc_target_summary_add_node(struct ckc_summary_line *line, enum ckc_node_id node_id,
                                 const struct ckc_clock *clk)
{
    uint32_t value;
    bool enable;

    if (clk->type == CKC_CLK_TYPE_LINK) {
        return;
    }

    ckc_summary_add_offset(line, clk->offset);

    if (clk->type == CKC_CLK_TYPE_PLL) {
        ckc_summary_add_pll(line, node_id);
    }
    if (clk->type == CKC_CLK_TYPE_GATE) {
        ckc_summary_add_dec(line, ", pid: ", clk->bit, 3);
    }
    if (!ckc_target_mux_get_value(node_id, &value)) {
        ckc_summary_add_dec(line, ", selector: ", value, 0);
    }
    if (!ckc_target_div_get_value(node_id, &value)) {
        ckc_summary_add_dec(line, ", divider : ", (int64_t)value + 1, 0);
    }

    /* the other clocks have no switch */
    switch (clk->type) {
    case CKC_CLK_TYPE_PLL:
    case CKC_CLK_TYPE_PLL_IO:
    case CKC_CLK_TYPE_MCK:
    case CKC_CLK_TYPE_PCK:
    case CKC_CLK_TYPE_GCLK:
    case CKC_CLK_TYPE_GATE:
        if (!ckc_target_get_enable(node_id, &enable)) {
            ckc_summary_add_status(line, enable);
        }
        break;
    default:
        break;
    }
}
