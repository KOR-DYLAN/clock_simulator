// SPDX-License-Identifier: BSD-3-Clause
/* STM32MP23/25 register fields of the clock tree listing. */

#include "ckc_target.h"
#include "ckc_tool_summary.h"

/* The MSI counts to the RCC, because its rate is in a register there. */
bool ckc_target_summary_is_root(const struct ckc_clock *clk, enum ckc_sfr_block_id block_id)
{
    return clk->type == CKC_CLK_TYPE_MSI || !ckc_summary_is_in_block(clk, block_id);
}

static void ckc_summary_add_pll(struct ckc_summary_line *line, enum ckc_node_id node_id,
                                const struct ckc_clock *clk)
{
    union ckc_pll_config cfg;

    if (ckc_pll_get_config(node_id, &cfg)) {
        return;
    }

    ckc_summary_add_dec(line, ", refdiv: ", cfg.fracpll.refdiv, 2);
    ckc_summary_add_dec(line, ", fbdiv: ", cfg.fracpll.fbdiv, 3);
    if (clk->sfr_type == CKC_PLL_ID_FRACPLL) {
        ckc_summary_add_dec(line, ", frac: ", cfg.fracpll.frac, 8);
    }
    ckc_summary_add_dec(line, ", divider : ", (int64_t)cfg.fracpll.postdiv1 * cfg.fracpll.postdiv2,
                        0);
    if (clk->sfr_type == CKC_PLL_ID_FRACPLL) {
        ckc_summary_add_dec(line, ", spread: ", cfg.fracpll.spread_en, 0);
    }
}

void ckc_target_summary_add_node(struct ckc_summary_line *line, enum ckc_node_id node_id,
                                 const struct ckc_clock *clk)
{
    uint32_t value;
    bool enable;

    if (clk->type == CKC_CLK_TYPE_LINK || clk->type == CKC_CLK_TYPE_MSI) {
        return;
    }

    ckc_summary_add_offset(line, clk->offset);

    if (clk->type == CKC_CLK_TYPE_PLL) {
        ckc_summary_add_pll(line, node_id, clk);
    }
    if (clk->type == CKC_CLK_TYPE_CHANNEL) {
        ckc_summary_add_dec(line, ", channel: ", clk->bit, 2);
    }
    if (!ckc_target_mux_get_value(node_id, &value)) {
        ckc_summary_add_dec(line, ", selector: ", value, 0);
    }
    if (!ckc_target_div_get_value(node_id, &value)) {
        ckc_summary_add_dec(line, ", divider : ", (int64_t)value + 1, 0);
    }

    /* the other clocks have no switch */
    if ((clk->type == CKC_CLK_TYPE_PLL || clk->type == CKC_CLK_TYPE_CHANNEL ||
         clk->type == CKC_CLK_TYPE_GATE || clk->sfr_type == CKC_MUX_MCO ||
         clk->sfr_type == CKC_MUX_RTC) &&
        clk->type != CKC_CLK_TYPE_DIV && !ckc_target_get_enable(node_id, &enable)) {
        ckc_summary_add_status(line, enable);
    }
}
