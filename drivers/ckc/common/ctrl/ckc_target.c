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
#define CKC_TREE_DEPTH_MAX 10U

void ckc_target_init(void)
{
    ckc_osc_init();
}

/* Rates */

static int64_t ckc_min_rate(int64_t a, int64_t b)
{
    return (a < b) ? a : b;
}

/* Rate of a PLL or an oscillator for a clock that takes it */
static int64_t ckc_clock_get_root_rate(const struct ckc_clock *clk, const struct ckc_clock *user)
{
    int64_t rate;
    bool en;

    if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_PLL) {
        rate = (user != NULL) ? ckc_ctrl_get_pll_rate(user, clk) : ckc_pll_clk_get_rate(clk);
    } else {
        en = (user != NULL) ? ckc_osc_get_enable(clk) : true;
        rate = en ? ckc_osc_get_rate(clk) : 0;
    }

    return rate;
}

/*
 * State of a clock that is no root. A clock without registers of its own passes its source on, and
 * the switch of a peripheral counts only for a user.
 */
static void ckc_clock_read(const struct ckc_clock *clk, const struct ckc_clock *user,
                           struct ckc_ctrl *ctrl)
{
    *ctrl = (struct ckc_ctrl){ .sel = 0U, .div = 1U, .en = true };

    if (ckc_clock_is_ctrl(clk)) {
        ckc_ctrl_read(clk, ctrl);
    } else if ((user != NULL) && (ckc_clock_get_type(clk) == CKC_CLK_TYPE_GATE)) {
        ctrl->en = ckc_periph_get_enable(clk);
    } else {
        /* always on */
    }
}

/*
 * Walk from the clock toward its source, collecting divisors, then divide the source rate once. A
 * clock that is off, or a reserved register value, gives 0 Hz; without a user, the first clock may
 * be off.
 */
int64_t ckc_clock_get_rate_for(const struct ckc_clock *clk, const struct ckc_clock *user)
{
    const struct ckc_clock *cur_user = user;
    const struct ckc_clock *cur = clk;
    int64_t divisor = 1;
    struct ckc_ctrl ctrl;
    uint32_t depth = 0U;
    int64_t rate = 0;

    while ((cur != NULL) && (depth < CKC_TREE_DEPTH_MAX)) {
        if ((ckc_clock_get_type(cur) == CKC_CLK_TYPE_PLL) || ckc_clock_is_osc(cur)) {
            rate = ckc_clock_get_root_rate(cur, cur_user) / divisor;
            cur = NULL;
        } else {
            ckc_clock_read(cur, cur_user, &ctrl);
            if ((ctrl.div == 0U) || ((cur_user != NULL) && !ctrl.en)) {
                cur = NULL;
            } else {
                divisor *= (int64_t)ctrl.div;
                cur_user = cur;
                cur = ckc_clock_get(ckc_clock_get_parent(cur, ctrl.sel));
                depth++;
            }
        }
    }

    return rate;
}

int64_t ckc_clock_get_source_rate(const struct ckc_clock *clk, uint32_t sel)
{
    return ckc_clock_get_rate_for(ckc_clock_get(ckc_clock_get_parent(clk, sel)), clk);
}

/* The clock itself may be off. */
int ckc_target_get_rate(enum ckc_node_id node_id, int64_t *rate)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    int ret = -ENOENT;

    if (clk != NULL) {
        *rate = ckc_clock_get_rate_for(clk, NULL);
        ret = 0;
    }

    return ret;
}

/* Choice of a source and a divisor */

bool ckc_ctrl_can_divide(const struct ckc_clock *clk, uint32_t div)
{
    bool valid = false;

    if (div != 0U) {
        valid = (div <= ckc_ctrl_get_max_div(clk));
    }
    if (valid) {
        valid = (ckc_ctrl_round_div(clk, div) == div);
    }

    return valid;
}

uint32_t ckc_ctrl_find_div(const struct ckc_clock *clk, int64_t src_rate, int64_t rate)
{
    int64_t div = (rate < src_rate) ? ((src_rate / (rate + 1)) + 1) : 1;
    uint32_t max_div = ckc_ctrl_get_max_div(clk);

    return (div <= (int64_t)max_div) ? ckc_ctrl_round_div(clk, (uint32_t)div) : 0U;
}

/*
 * Take a source as the choice when it gives a higher rate, or the same one as the current source.
 * The result tells whether the source runs.
 */
static bool ckc_ctrl_try_source(const struct ckc_clock *clk, uint32_t sel, int64_t limit,
                                const struct ckc_ctrl *ctrl, struct ckc_ctrl_choice *choice)
{
    struct ckc_ctrl_choice cur = { .sel = sel };

    cur.src_rate = ckc_clock_get_source_rate(clk, sel);
    if (cur.src_rate != 0) {
        cur.div = ckc_ctrl_find_div(clk, cur.src_rate, limit);
    }
    if (cur.div != 0U) {
        cur.rate = cur.src_rate / (int64_t)cur.div;
        if ((cur.rate > choice->rate) || ((cur.rate == choice->rate) && (sel == ctrl->sel))) {
            *choice = cur;
        }
    }

    return cur.src_rate != 0;
}

/*
 * Highest rate that is neither above the requested one nor above the limit of the clock. Between
 * sources that give the same rate, the current one stays, then the lowest select value is taken.
 * ctrl becomes the current state.
 */
static int ckc_ctrl_find_rate(const struct ckc_clock *clk, int64_t rate, uint32_t flags,
                              struct ckc_ctrl *ctrl, struct ckc_ctrl_choice *choice)
{
    bool fixed = (flags & CKC_RATE_F_FIXED) != 0U;
    bool has_source = false;
    int64_t limit;
    uint32_t sel;
    int ret;

    if (!ckc_clock_is_ctrl(clk)) {
        ret = -ENOENT;
    } else if (rate <= 0) {
        ret = -EPERM;
    } else {
        limit = ckc_min_rate(rate, ckc_ctrl_get_max_rate(clk));
        ckc_ctrl_read(clk, ctrl);
        *choice = (struct ckc_ctrl_choice){ 0 };

        for (sel = 0U; sel < clk->num_parents; sel++) {
            if (!fixed || (sel == CKC_RATE_F_GET_SRC_CLK(flags))) {
                if (ckc_ctrl_try_source(clk, sel, limit, ctrl, choice)) {
                    has_source = true;
                }
            }
        }

        if (choice->rate != 0) {
            ret = 0;
        } else if (has_source) {
            ret = -EPERM;
        } else if (fixed) {
            ret = -ENODEV;
        } else {
            ret = -ESRCH;
        }
    }

    return ret;
}

static int ckc_ctrl_change(const struct ckc_clock *clk, const struct ckc_ctrl *old,
                           const struct ckc_ctrl_choice *choice)
{
    bool same = (choice->sel == old->sel) && (choice->div == old->div);

    return same ? 0 : ckc_ctrl_set(clk, old, choice);
}

/* The same for a source and divisor that ckc_ctrl_find_rate() did not choose */
static int ckc_ctrl_change_checked(const struct ckc_clock *clk, const struct ckc_ctrl *old,
                                   struct ckc_ctrl_choice *choice)
{
    choice->rate = choice->src_rate / (int64_t)choice->div;

    return (choice->rate > ckc_ctrl_get_max_rate(clk)) ? -EPERM : ckc_ctrl_change(clk, old, choice);
}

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

/* Parents */

int ckc_target_parent_to_rate_flags(enum ckc_node_id node_id, enum ckc_node_id parent_id,
                                    uint32_t *flags)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    int ret = -ENOENT;
    uint32_t sel;

    *flags = CKC_RATE_F_AUTO;

    if ((clk != NULL) && (clk->num_parents != 0U)) {
        ret = ckc_clock_find_parent(clk, parent_id, &sel);
        if ((ret == 0) && (clk->num_parents > 1U)) {
            *flags = CKC_RATE_F_SRC_CLK(sel);
        }
    }

    return ret;
}

int ckc_target_set_parent(enum ckc_node_id node_id, enum ckc_node_id parent_id)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    int ret = -ENOENT;
    uint32_t sel;

    if ((clk != NULL) && (clk->num_parents > 1U)) {
        ret = ckc_clock_find_parent(clk, parent_id, &sel);
        if (ret == 0) {
            ret = ckc_target_mux_set_value(node_id, sel);
        }
    }

    return ret;
}

int ckc_target_get_parent(enum ckc_node_id node_id, enum ckc_node_id *parent_id)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    uint32_t sel = 0U;
    int ret = 0;

    if ((clk == NULL) || (clk->num_parents == 0U)) {
        ret = -ENOENT;
    } else if (clk->num_parents > 1U) {
        ret = ckc_target_mux_get_value(node_id, &sel);
    } else {
        /* the only parent */
    }

    if (ret == 0) {
        *parent_id = ckc_clock_get_parent(clk, sel);
        if (*parent_id != CKC_INVALID_NODE_ID) {
            ret = 0;
        } else {
            ret = -ENODEV;
        }
    }

    return ret;
}

/* -ERANGE means that the list does not fit; the count is 0 then. */
int ckc_target_get_possible_parents(enum ckc_node_id node_id, enum ckc_node_id *parent_ids,
                                    uint16_t max_parents, uint16_t *num_parents)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    enum ckc_node_id parent_id;
    uint16_t count = 0U;
    uint32_t sel;
    int ret = 0;

    *num_parents = 0U;

    if (max_parents == 0U) {
        ret = -ERANGE;
    } else if ((clk == NULL) || (clk->num_parents == 0U)) {
        ret = -ENOENT;
    } else {
        for (sel = 0U; sel < clk->num_parents; sel++) {
            parent_id = ckc_clock_get_parent(clk, sel);
            if (parent_id != CKC_INVALID_NODE_ID) {
                if (count == max_parents) {
                    ret = -ERANGE;
                    break;
                }
                parent_ids[count] = parent_id;
                count++;
            }
        }
    }
    if (ret == 0) {
        *num_parents = count;
    }

    return ret;
}

/* Switches */

/* The source may have changed since the clock was set, so its limit is checked again. */
static bool ckc_ctrl_may_start(const struct ckc_clock *clk, const struct ckc_ctrl *ctrl)
{
    bool allowed = false;
    int64_t rate;

    if (ctrl->div != 0U) {
        rate = ckc_clock_get_source_rate(clk, ctrl->sel) / (int64_t)ctrl->div;
        allowed = (rate <= ckc_ctrl_get_max_rate(clk));
    }

    return allowed;
}

static int ckc_ctrl_switch(const struct ckc_clock *clk, bool enable)
{
    struct ckc_ctrl ctrl;
    bool allowed = true;
    int ret = 0;

    ckc_ctrl_read(clk, &ctrl);
    if (enable != ctrl.en) {
        if (enable) {
            allowed = ckc_ctrl_may_start(clk, &ctrl);
        }
        ret = allowed ? ckc_ctrl_set_enable(clk, &ctrl, enable) : -EPERM;
    }

    return ret;
}

int ckc_target_set_enable(enum ckc_node_id node_id, bool enable)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    int ret;

    if (clk == NULL) {
        ret = -ENOENT;
    } else if (ckc_clock_is_osc(clk)) {
        ret = ckc_osc_set_enable(clk, enable);
    } else if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_PLL) {
        ret = ckc_pll_clk_set_enable(clk, enable);
    } else if (!ckc_clock_is_ctrl(clk)) {
        ret = ckc_target_gate_set_enable(node_id, enable);
    } else {
        ret = ckc_ctrl_has_switch(clk) ? ckc_ctrl_switch(clk, enable) : -ENOENT;
    }

    return ret;
}

/* Clocks without a switch report enabled. */
int ckc_target_get_enable(enum ckc_node_id node_id, bool *enable)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    struct ckc_ctrl ctrl;
    int ret = 0;

    if (clk == NULL) {
        ret = -ENOENT;
    } else if (ckc_clock_is_osc(clk)) {
        *enable = ckc_osc_get_enable(clk);
    } else if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_PLL) {
        *enable = ckc_pll_clk_get_enable(clk);
    } else if (ckc_clock_is_ctrl(clk)) {
        ckc_ctrl_read(clk, &ctrl);
        *enable = ctrl.en;
    } else {
        ret = ckc_target_gate_get_enable(node_id, enable);
    }

    return ret;
}

/* There is no node for a reserved bit. */
bool ckc_target_is_reserved_node(enum ckc_node_id node_id)
{
    return ckc_clock_get(node_id) == NULL;
}

int ckc_target_gate_set_enable(enum ckc_node_id node_id, bool enable)
{
    const struct ckc_clock *clk = ckc_clock_get_typed(node_id, CKC_CLK_TYPE_GATE);

    return (clk != NULL) ? ckc_periph_set_enable(clk, enable) : -ENOENT;
}

/* Nodes without a clock gate report enabled. */
int ckc_target_gate_get_enable(enum ckc_node_id node_id, bool *enable)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    bool is_gate;
    int ret = -ENOENT;

    if (clk != NULL) {
        is_gate = (ckc_clock_get_type(clk) == CKC_CLK_TYPE_GATE);
        *enable = is_gate ? ckc_periph_get_enable(clk) : true;
        ret = 0;
    }

    return ret;
}

/* Source select and divider */

/*
 * The clock keeps its rate on the new source, or takes the next lower one, or the lowest possible
 * one if that is still higher. A clock without a rate keeps its divisor, unless the clock would be
 * too fast with it.
 */
static uint32_t ckc_ctrl_find_mux_div(const struct ckc_clock *clk, const struct ckc_ctrl *old,
                                      int64_t src_rate)
{
    int64_t rate = (old->div != 0U) ? ckc_clock_get_source_rate(clk, old->sel) : 0;
    uint32_t div = 0U;

    if (rate == 0) {
        rate = src_rate;
    }
    if (old->div != 0U) {
        rate /= (int64_t)old->div;
    }
    rate = ckc_min_rate(rate, ckc_ctrl_get_max_rate(clk));

    if (rate != 0) {
        div = ckc_ctrl_find_div(clk, src_rate, rate);
    }

    return (div != 0U) ? div : ckc_ctrl_get_max_div(clk);
}

int ckc_target_mux_set_value(enum ckc_node_id node_id, uint32_t value)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    struct ckc_ctrl_choice choice = { .sel = value };
    struct ckc_ctrl ctrl;
    int ret = 0;

    if ((clk == NULL) || (clk->num_parents <= 1U)) {
        ret = -ENOENT;
    } else if (value >= clk->num_parents) {
        ret = -ERANGE;
    } else {
        choice.src_rate = ckc_clock_get_source_rate(clk, value);
        ckc_ctrl_read(clk, &ctrl);
        if (choice.src_rate == 0) {
            ret = -ENODEV;
        } else if (ctrl.sel != value) {
            choice.div = ckc_ctrl_find_mux_div(clk, &ctrl, choice.src_rate);
            ret = ckc_ctrl_change_checked(clk, &ctrl, &choice);
        } else {
            /* selected already */
        }
    }

    return ret;
}

int ckc_target_mux_get_value(enum ckc_node_id node_id, uint32_t *value)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    struct ckc_ctrl ctrl;
    int ret = -ENOENT;

    if ((clk != NULL) && (clk->num_parents > 1U)) {
        ckc_ctrl_read(clk, &ctrl);
        *value = ctrl.sel;
        ret = 0;
    }

    return ret;
}

static bool ckc_clock_has_divider(const struct ckc_clock *clk)
{
    return (clk != NULL) && ckc_clock_is_ctrl(clk) && ckc_ctrl_has_divider(clk);
}

/* value is the divisor minus 1, also where the register holds a code. */
int ckc_target_div_set_value(enum ckc_node_id node_id, uint32_t value)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    struct ckc_ctrl_choice choice;
    struct ckc_ctrl ctrl;
    int ret;

    if (!ckc_clock_has_divider(clk)) {
        ret = -ENOENT;
    } else if (value == UINT32_MAX) {
        ret = -ERANGE;
    } else if (!ckc_ctrl_can_divide(clk, value + 1U)) {
        ret = -ERANGE;
    } else {
        ckc_ctrl_read(clk, &ctrl);
        choice.sel = ctrl.sel;
        choice.div = value + 1U;
        choice.src_rate = ckc_clock_get_source_rate(clk, choice.sel);
        ret = ckc_ctrl_change_checked(clk, &ctrl, &choice);
    }

    return ret;
}

int ckc_target_div_get_value(enum ckc_node_id node_id, uint32_t *value)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    struct ckc_ctrl ctrl;
    int ret = -ENOENT;

    if (ckc_clock_has_divider(clk)) {
        ckc_ctrl_read(clk, &ctrl);
        if (ctrl.div != 0U) {
            *value = ctrl.div - 1U;
            ret = 0;
        } else {
            ret = -ENODATA;
        }
    }

    return ret;
}
