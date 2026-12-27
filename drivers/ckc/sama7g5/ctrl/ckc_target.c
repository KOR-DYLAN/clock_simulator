// SPDX-License-Identifier: BSD-3-Clause
/* SAMA7G5 clock control. */

#include "ckc_target.h"
#include "ckc_mmio.h"
#include "ckc_pll.h"
#include "ckc_reg.h"
#include "ckc_target_ctrl.h"
#include "ckc_target_offset.h"
#include "ckc_target_osc.h"
#include "ckc_target_pll.h"

/* Levels from a node to its PLL or oscillator: gate, MCK1, MCK0, FCLK, PLL */
#define CKC_TREE_DEPTH_MAX 6

/* The CPU clock is FCLK * n / 16. */
#define CKC_CPU_RATIO_MAX 16

void ckc_target_init(void)
{
    ckc_clock_set_external_rate(&ckc_clock_table[CKC_MAIN_XTAL], CKC_MAIN_XTAL_RATE);
}

/* n of the CPU clock for a rate; 0 when even n = 1 is too fast */
static int64_t ckc_cpu_find_ratio(const struct ckc_clock *clk, int64_t rate, int64_t *best_rate)
{
    int64_t src_rate;
    int64_t ratio;

    if (ckc_target_get_rate(ckc_clock_get_parent(clk, 0), &src_rate) || !src_rate) {
        return 0;
    }

    ratio = CKC_CPU_RATIO_MAX;
    while (ratio > 0 && src_rate * ratio / CKC_CPU_RATIO_MAX > rate) {
        ratio--;
    }
    *best_rate = src_rate * ratio / CKC_CPU_RATIO_MAX;

    return ratio;
}

int ckc_target_determine_rate(enum ckc_node_id node_id, struct ckc_rate_request *request,
                              uint32_t flags)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    struct ckc_ctrl_choice choice;
    int ret;

    if (!clk) {
        return -ENOENT;
    }

    if (clk->type == CKC_CLK_TYPE_PLL) {
        return ckc_pll_clk_determine_rate(clk, request);
    }
    if (clk->type == CKC_CLK_TYPE_EXTERNAL) {
        request->best_parent_id = CKC_INVALID_NODE_ID;
        request->best_parent_rate = 0;
        return 0;
    }
    if (clk->type == CKC_CLK_TYPE_RATIO) {
        if (!ckc_cpu_find_ratio(clk, request->rate, &choice.rate)) {
            return -EPERM;
        }
        request->rate = choice.rate;
        request->best_parent_id = ckc_clock_get_parent(clk, 0);
        return ckc_target_get_rate(request->best_parent_id, &request->best_parent_rate);
    }
    if (!ckc_clock_is_ctrl(clk)) {
        return -ENOENT;
    }

    ret = ckc_ctrl_find_rate(clk, request->rate, flags, &choice);
    if (ret) {
        return ret;
    }
    request->rate = choice.rate;
    request->best_parent_id = ckc_clock_get_parent(clk, choice.sel);
    request->best_parent_rate = choice.src_rate;

    return 0;
}

int ckc_target_set_rate(enum ckc_node_id node_id, int64_t rate, uint32_t flags)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    struct ckc_ctrl_choice choice;
    int64_t ratio;
    int ret;

    if (rate < 0) {
        return -ERANGE;
    }
    if (!clk) {
        return -ENOENT;
    }

    if (clk->type == CKC_CLK_TYPE_PLL) {
        return ckc_pll_clk_set_rate(clk, rate);
    }
    if (ckc_clock_is_osc(clk)) {
        return ckc_osc_set_rate(clk, rate);
    }
    if (clk->type == CKC_CLK_TYPE_RATIO) {
        ratio = ckc_cpu_find_ratio(clk, rate, &choice.rate);
        return ratio ? ckc_reg_set_field(ckc_clock_get_addr(clk), PMC_CPU_RATIO_RATIO,
                                         (uint32_t)ratio - 1, 0)
                     : -EPERM;
    }
    if (!ckc_clock_is_ctrl(clk)) {
        return -ENOENT;
    }

    ret = ckc_ctrl_find_rate(clk, rate, flags, &choice);

    return ret ? ret : ckc_ctrl_set(clk, choice.sel, choice.div);
}

static int64_t ckc_cpu_get_rate(const struct ckc_clock *clk)
{
    uint32_t reg = ckc_mmio_read32(ckc_clock_get_addr(clk));
    int64_t src_rate;

    if (ckc_target_get_rate(ckc_clock_get_parent(clk, 0), &src_rate)) {
        return 0;
    }

    return src_rate * ((int64_t)ckc_field_get(PMC_CPU_RATIO_RATIO, reg) + 1) / CKC_CPU_RATIO_MAX;
}

static bool ckc_is_on(const struct ckc_clock *clk)
{
    struct ckc_ctrl ctrl;

    if (ckc_clock_is_osc(clk)) {
        return ckc_osc_get_enable(clk);
    }
    if (clk->type == CKC_CLK_TYPE_PLL) {
        return ckc_pll_clk_get_enable(clk);
    }
    if (clk->type == CKC_CLK_TYPE_GATE) {
        return ckc_periph_get_enable(clk);
    }
    if (ckc_clock_is_ctrl(clk)) {
        ckc_ctrl_read(clk, &ctrl);
        return ctrl.en;
    }

    /* the CPU clock and MCK2 have no switch */
    return true;
}

/*
 * Walk from the node toward its source, collecting divisors, then divide the source rate once. The
 * node itself may be off, but a source that is off, or a reserved register value, gives 0 Hz.
 */
int ckc_target_get_rate(enum ckc_node_id node_id, int64_t *rate)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    struct ckc_ctrl ctrl;
    int64_t divisor = 1;
    int depth;

    if (!clk) {
        return -ENOENT;
    }

    *rate = 0;
    if (clk->type == CKC_CLK_TYPE_RATIO) {
        *rate = ckc_cpu_get_rate(clk);
        return 0;
    }

    for (depth = 0; depth < CKC_TREE_DEPTH_MAX && clk; depth++) {
        if (depth && !ckc_is_on(clk)) {
            return 0;
        }

        if (ckc_clock_is_osc(clk)) {
            *rate = ckc_osc_get_rate(clk) / divisor;
            return 0;
        }
        if (clk->type == CKC_CLK_TYPE_PLL) {
            *rate = ckc_pll_clk_get_rate(clk) / divisor;
            return 0;
        }

        ctrl.sel = 0;
        if (ckc_clock_is_ctrl(clk)) {
            ckc_ctrl_read(clk, &ctrl);
            if (!ctrl.div) {
                return 0;
            }
            divisor *= ctrl.div;
        }
        if (clk->type == CKC_CLK_TYPE_PLL_IO) {
            *rate = ckc_pll_get_core_rate(clk) / divisor;
            return 0;
        }

        clk = ckc_clock_get(ckc_clock_get_parent(clk, ctrl.sel));
    }

    return 0;
}

int ckc_target_parent_to_rate_flags(enum ckc_node_id node_id, enum ckc_node_id parent_id,
                                    uint32_t *flags)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    uint32_t sel;
    int ret;

    *flags = CKC_RATE_F_AUTO;

    if (!clk || !clk->num_parents) {
        return -ENOENT;
    }

    ret = ckc_clock_find_parent(clk, parent_id, &sel);
    if (!ret && clk->num_parents > 1) {
        *flags = CKC_RATE_F_SRC_CLK(sel);
    }

    return ret;
}

int ckc_target_set_parent(enum ckc_node_id node_id, enum ckc_node_id parent_id)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    uint32_t sel;
    int ret;

    if (!clk || clk->num_parents <= 1) {
        return -ENOENT;
    }

    ret = ckc_clock_find_parent(clk, parent_id, &sel);

    return ret ? ret : ckc_target_mux_set_value(node_id, sel);
}

int ckc_target_get_parent(enum ckc_node_id node_id, enum ckc_node_id *parent_id)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    uint32_t sel = 0;

    if (!clk || !clk->num_parents) {
        return -ENOENT;
    }
    if (clk->num_parents > 1) {
        ckc_target_mux_get_value(node_id, &sel);
    }

    *parent_id = ckc_clock_get_parent(clk, sel);

    return *parent_id != CKC_INVALID_NODE_ID ? 0 : -ENODEV;
}

/* -ERANGE means that the list does not fit; the count is 0 then. */
int ckc_target_get_possible_parents(enum ckc_node_id node_id, enum ckc_node_id *parent_ids,
                                    uint16_t max_parents, uint16_t *num_parents)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    enum ckc_node_id parent_id;
    uint16_t count = 0;
    uint32_t sel;

    *num_parents = 0;

    if (!max_parents) {
        return -ERANGE;
    }
    if (!clk || !clk->num_parents) {
        return -ENOENT;
    }

    for (sel = 0; sel < clk->num_parents; sel++) {
        parent_id = ckc_clock_get_parent(clk, sel);
        if (parent_id == CKC_INVALID_NODE_ID) {
            continue;
        }
        if (count == max_parents) {
            return -ERANGE;
        }
        parent_ids[count] = parent_id;
        count++;
    }
    *num_parents = count;

    return 0;
}

int ckc_target_set_enable(enum ckc_node_id node_id, bool enable)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);

    if (!clk) {
        return -ENOENT;
    }
    if (ckc_clock_is_osc(clk)) {
        return ckc_osc_set_enable(clk, enable);
    }
    if (clk->type == CKC_CLK_TYPE_PLL) {
        return ckc_pll_clk_set_enable(clk, enable);
    }
    if (ckc_clock_is_ctrl(clk)) {
        return ckc_ctrl_set_enable(clk, enable);
    }

    return ckc_target_gate_set_enable(node_id, enable);
}

/* Clocks without a switch report enabled. */
int ckc_target_get_enable(enum ckc_node_id node_id, bool *enable)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);

    if (!clk) {
        return -ENOENT;
    }

    *enable = ckc_is_on(clk);

    return 0;
}

/* This chip has no node for a reserved bit. */
bool ckc_target_is_reserved_node(enum ckc_node_id node_id)
{
    return !ckc_clock_get(node_id);
}

/*
 * The clock keeps its rate on the new source, or takes the next lower one, or the lowest possible
 * one if that is still higher. A clock without a rate keeps its divisor, unless the clock would be
 * too fast with it.
 */
int ckc_target_mux_set_value(enum ckc_node_id node_id, uint32_t value)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    struct ckc_ctrl_choice choice;
    struct ckc_ctrl ctrl;
    int64_t src_rate;
    int64_t rate;
    int ret;

    if (!clk || clk->num_parents <= 1) {
        return -ENOENT;
    }
    if (value >= clk->num_parents) {
        return -ERANGE;
    }
    if (ckc_clock_is_osc(clk)) {
        return ckc_osc_set_select(clk, value);
    }

    src_rate = ckc_ctrl_get_source_rate(clk, value);
    if (!src_rate) {
        return -ENODEV;
    }
    ckc_ctrl_read(clk, &ctrl);
    if (ctrl.sel == value) {
        return 0;
    }

    ret = ckc_target_get_rate(node_id, &rate);
    if (ret) {
        return ret;
    }
    if (!rate) {
        rate = src_rate / (ctrl.div ? ctrl.div : 1);
    }

    if (ckc_ctrl_find_rate(clk, rate, CKC_RATE_F_SRC_CLK(value), &choice)) {
        choice.div = ckc_ctrl_get_max_div(clk);
    }

    return ckc_ctrl_set(clk, value, choice.div);
}

int ckc_target_mux_get_value(enum ckc_node_id node_id, uint32_t *value)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    struct ckc_ctrl ctrl;

    if (!clk || clk->num_parents <= 1) {
        return -ENOENT;
    }

    if (ckc_clock_is_osc(clk)) {
        *value = ckc_osc_get_select(clk);
    } else {
        ckc_ctrl_read(clk, &ctrl);
        *value = ctrl.sel;
    }

    return 0;
}

/* value is the divisor minus 1, also where the register holds a code. */
int ckc_target_div_set_value(enum ckc_node_id node_id, uint32_t value)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    struct ckc_ctrl ctrl;

    if (!clk || !ckc_clock_is_ctrl(clk)) {
        return -ENOENT;
    }
    if (value == UINT32_MAX || !ckc_ctrl_has_div(clk, value + 1)) {
        return -ERANGE;
    }

    ckc_ctrl_read(clk, &ctrl);

    return ckc_ctrl_set(clk, ctrl.sel, value + 1);
}

int ckc_target_div_get_value(enum ckc_node_id node_id, uint32_t *value)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    struct ckc_ctrl ctrl;

    if (!clk || !ckc_clock_is_ctrl(clk)) {
        return -ENOENT;
    }

    ckc_ctrl_read(clk, &ctrl);
    if (!ctrl.div) {
        return -ENODATA;
    }
    *value = ctrl.div - 1;

    return 0;
}

int ckc_target_gate_set_enable(enum ckc_node_id node_id, bool enable)
{
    const struct ckc_clock *clk = ckc_clock_get_typed(node_id, CKC_CLK_TYPE_GATE);

    return clk ? ckc_periph_set_enable(clk, enable) : -ENOENT;
}

/* Nodes without a clock gate report enabled. */
int ckc_target_gate_get_enable(enum ckc_node_id node_id, bool *enable)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);

    if (!clk) {
        return -ENOENT;
    }

    *enable = clk->type != CKC_CLK_TYPE_GATE || ckc_periph_get_enable(clk);

    return 0;
}
