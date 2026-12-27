// SPDX-License-Identifier: BSD-3-Clause
/*
 * Clock control behind ckc.h for a chipset that implements ckc_ctrl.h, ckc_osc.h and ckc_pll.h.
 *
 * A chipset that needs another way has a ckc_target.c of its own, which takes the place of this
 * file.
 */

#include "ckc_target.h"
#include "ckc_ctrl.h"
#include "ckc_osc.h"
#include "ckc_pll.h"

/* More levels than any clock tree has, against an endless loop */
#define CKC_TREE_DEPTH_MAX 10

void ckc_target_init(void)
{
    ckc_osc_init();
}

/* Rates */

/*
 * Walk from the clock toward its source, collecting divisors, then divide the source rate once. A
 * clock that is off, or a reserved register value, gives 0 Hz; without a user, the first clock may
 * be off.
 */
int64_t ckc_clock_get_rate_for(const struct ckc_clock *clk, const struct ckc_clock *user)
{
    int64_t divisor = 1;
    struct ckc_ctrl ctrl;
    int depth;

    for (depth = 0; depth < CKC_TREE_DEPTH_MAX && clk; depth++) {
        if (clk->type == CKC_CLK_TYPE_PLL) {
            return (user ? ckc_ctrl_get_pll_rate(user, clk) : ckc_pll_clk_get_rate(clk)) / divisor;
        }
        if (ckc_clock_is_osc(clk)) {
            return user && !ckc_osc_get_enable(clk) ? 0 : ckc_osc_get_rate(clk) / divisor;
        }

        ctrl = (struct ckc_ctrl){ .div = 1, .en = true };
        if (ckc_clock_is_ctrl(clk)) {
            ckc_ctrl_read(clk, &ctrl);
        } else if (user && clk->type == CKC_CLK_TYPE_GATE) {
            ctrl.en = ckc_periph_get_enable(clk);
        }
        if (!ctrl.div || (user && !ctrl.en)) {
            return 0;
        }

        divisor *= ctrl.div;
        user = clk;
        clk = ckc_clock_get(ckc_clock_get_parent(clk, ctrl.sel));
    }

    return 0;
}

int64_t ckc_clock_get_source_rate(const struct ckc_clock *clk, uint32_t sel)
{
    return ckc_clock_get_rate_for(ckc_clock_get(ckc_clock_get_parent(clk, sel)), clk);
}

/* The clock itself may be off. */
int ckc_target_get_rate(enum ckc_node_id node_id, int64_t *rate)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);

    if (!clk) {
        return -ENOENT;
    }

    *rate = ckc_clock_get_rate_for(clk, NULL);

    return 0;
}

/* Choice of a source and a divisor */

bool ckc_ctrl_can_divide(const struct ckc_clock *clk, uint32_t div)
{
    return div && div <= ckc_ctrl_get_max_div(clk) && ckc_ctrl_round_div(clk, div) == div;
}

uint32_t ckc_ctrl_find_div(const struct ckc_clock *clk, int64_t src_rate, int64_t rate)
{
    int64_t div = rate < src_rate ? src_rate / (rate + 1) + 1 : 1;

    return div <= ckc_ctrl_get_max_div(clk) ? ckc_ctrl_round_div(clk, (uint32_t)div) : 0;
}

/*
 * Highest rate that is neither above the requested one nor above the limit of the clock. Between
 * sources that give the same rate, the current one stays, then the lowest select value is taken.
 * ctrl becomes the current state.
 */
static int ckc_ctrl_find_rate(const struct ckc_clock *clk, int64_t rate, uint32_t flags,
                              struct ckc_ctrl *ctrl, struct ckc_ctrl_choice *choice)
{
    bool fixed = flags & CKC_RATE_F_FIXED;
    struct ckc_ctrl_choice cur;
    bool has_source = false;
    int64_t max_rate;

    if (!ckc_clock_is_ctrl(clk)) {
        return -ENOENT;
    }
    if (rate <= 0) {
        return -EPERM;
    }
    max_rate = ckc_ctrl_get_max_rate(clk);
    rate = rate < max_rate ? rate : max_rate;

    ckc_ctrl_read(clk, ctrl);
    *choice = (struct ckc_ctrl_choice){ 0 };

    for (cur.sel = 0; cur.sel < clk->num_parents; cur.sel++) {
        if (fixed && cur.sel != CKC_RATE_F_GET_SRC_CLK(flags)) {
            continue;
        }
        cur.src_rate = ckc_clock_get_source_rate(clk, cur.sel);
        if (!cur.src_rate) {
            continue;
        }
        has_source = true;

        cur.div = ckc_ctrl_find_div(clk, cur.src_rate, rate);
        if (!cur.div) {
            continue;
        }
        cur.rate = cur.src_rate / cur.div;
        if (cur.rate > choice->rate || (cur.rate == choice->rate && cur.sel == ctrl->sel)) {
            *choice = cur;
        }
    }

    if (!has_source) {
        return fixed ? -ENODEV : -ESRCH;
    }

    return choice->rate ? 0 : -EPERM;
}

static int ckc_ctrl_change(const struct ckc_clock *clk, const struct ckc_ctrl *old,
                           const struct ckc_ctrl_choice *choice)
{
    if (choice->sel == old->sel && choice->div == old->div) {
        return 0;
    }

    return ckc_ctrl_set(clk, old, choice);
}

/* The same for a source and divisor that ckc_ctrl_find_rate() did not choose */
static int ckc_ctrl_change_checked(const struct ckc_clock *clk, const struct ckc_ctrl *old,
                                   struct ckc_ctrl_choice *choice)
{
    choice->rate = choice->src_rate / choice->div;

    return choice->rate > ckc_ctrl_get_max_rate(clk) ? -EPERM : ckc_ctrl_change(clk, old, choice);
}

int ckc_target_determine_rate(enum ckc_node_id node_id, struct ckc_rate_request *request,
                              uint32_t flags)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    struct ckc_ctrl_choice choice;
    struct ckc_ctrl ctrl;
    int ret;

    if (!clk) {
        return -ENOENT;
    }
    if (clk->type == CKC_CLK_TYPE_PLL) {
        return ckc_pll_clk_determine_rate(clk, request);
    }
    if (ckc_clock_is_osc(clk)) {
        ret = ckc_osc_round_rate(clk, &request->rate);
        if (!ret) {
            request->best_parent_id = ckc_clock_get_parent(clk, 0);
            request->best_parent_rate = ckc_clock_get_source_rate(clk, 0);
        }
        return ret;
    }

    ret = ckc_ctrl_find_rate(clk, request->rate, flags, &ctrl, &choice);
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
    struct ckc_ctrl ctrl;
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

    ret = ckc_ctrl_find_rate(clk, rate, flags, &ctrl, &choice);

    return ret ? ret : ckc_ctrl_change(clk, &ctrl, &choice);
}

/* Parents */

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

/* Switches */

/* The source may have changed since the clock was set, so its limit is checked again. */
int ckc_target_set_enable(enum ckc_node_id node_id, bool enable)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    struct ckc_ctrl ctrl;

    if (!clk) {
        return -ENOENT;
    }
    if (ckc_clock_is_osc(clk)) {
        return ckc_osc_set_enable(clk, enable);
    }
    if (clk->type == CKC_CLK_TYPE_PLL) {
        return ckc_pll_clk_set_enable(clk, enable);
    }
    if (!ckc_clock_is_ctrl(clk)) {
        return ckc_target_gate_set_enable(node_id, enable);
    }
    if (!ckc_ctrl_has_switch(clk)) {
        return -ENOENT;
    }

    ckc_ctrl_read(clk, &ctrl);
    if (enable == ctrl.en) {
        return 0;
    }
    if (enable && (!ctrl.div || ckc_clock_get_source_rate(clk, ctrl.sel) / ctrl.div >
                                    ckc_ctrl_get_max_rate(clk))) {
        return -EPERM;
    }

    return ckc_ctrl_set_enable(clk, &ctrl, enable);
}

/* Clocks without a switch report enabled. */
int ckc_target_get_enable(enum ckc_node_id node_id, bool *enable)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    struct ckc_ctrl ctrl;

    if (!clk) {
        return -ENOENT;
    }

    if (ckc_clock_is_osc(clk)) {
        *enable = ckc_osc_get_enable(clk);
    } else if (clk->type == CKC_CLK_TYPE_PLL) {
        *enable = ckc_pll_clk_get_enable(clk);
    } else if (ckc_clock_is_ctrl(clk)) {
        ckc_ctrl_read(clk, &ctrl);
        *enable = ctrl.en;
    } else {
        return ckc_target_gate_get_enable(node_id, enable);
    }

    return 0;
}

/* There is no node for a reserved bit. */
bool ckc_target_is_reserved_node(enum ckc_node_id node_id)
{
    return !ckc_clock_get(node_id);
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

/* Source select and divider */

/*
 * The clock keeps its rate on the new source, or takes the next lower one, or the lowest possible
 * one if that is still higher. A clock without a rate keeps its divisor, unless the clock would be
 * too fast with it.
 */
int ckc_target_mux_set_value(enum ckc_node_id node_id, uint32_t value)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    struct ckc_ctrl_choice choice = { .sel = value };
    struct ckc_ctrl ctrl;
    int64_t max_rate;
    int64_t rate;

    if (!clk || clk->num_parents <= 1) {
        return -ENOENT;
    }
    if (value >= clk->num_parents) {
        return -ERANGE;
    }

    choice.src_rate = ckc_clock_get_source_rate(clk, value);
    if (!choice.src_rate) {
        return -ENODEV;
    }
    ckc_ctrl_read(clk, &ctrl);
    if (ctrl.sel == value) {
        return 0;
    }

    rate = ctrl.div ? ckc_clock_get_source_rate(clk, ctrl.sel) : 0;
    rate = (rate ? rate : choice.src_rate) / (ctrl.div ? ctrl.div : 1);
    max_rate = ckc_ctrl_get_max_rate(clk);
    rate = rate < max_rate ? rate : max_rate;

    choice.div = rate ? ckc_ctrl_find_div(clk, choice.src_rate, rate) : 0;
    if (!choice.div) {
        choice.div = ckc_ctrl_get_max_div(clk);
    }

    return ckc_ctrl_change_checked(clk, &ctrl, &choice);
}

int ckc_target_mux_get_value(enum ckc_node_id node_id, uint32_t *value)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    struct ckc_ctrl ctrl;

    if (!clk || clk->num_parents <= 1) {
        return -ENOENT;
    }

    ckc_ctrl_read(clk, &ctrl);
    *value = ctrl.sel;

    return 0;
}

static bool ckc_clock_has_divider(const struct ckc_clock *clk)
{
    return clk && ckc_clock_is_ctrl(clk) && ckc_ctrl_has_divider(clk);
}

/* value is the divisor minus 1, also where the register holds a code. */
int ckc_target_div_set_value(enum ckc_node_id node_id, uint32_t value)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    struct ckc_ctrl_choice choice;
    struct ckc_ctrl ctrl;

    if (!ckc_clock_has_divider(clk)) {
        return -ENOENT;
    }
    if (value == UINT32_MAX || !ckc_ctrl_can_divide(clk, value + 1)) {
        return -ERANGE;
    }

    ckc_ctrl_read(clk, &ctrl);
    choice.sel = ctrl.sel;
    choice.div = value + 1;
    choice.src_rate = ckc_clock_get_source_rate(clk, choice.sel);

    return ckc_ctrl_change_checked(clk, &ctrl, &choice);
}

int ckc_target_div_get_value(enum ckc_node_id node_id, uint32_t *value)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    struct ckc_ctrl ctrl;

    if (!ckc_clock_has_divider(clk)) {
        return -ENOENT;
    }

    ckc_ctrl_read(clk, &ctrl);
    if (!ctrl.div) {
        return -ENODATA;
    }
    *value = ctrl.div - 1;

    return 0;
}
