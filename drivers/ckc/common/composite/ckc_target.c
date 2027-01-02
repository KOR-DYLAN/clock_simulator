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

/* Rates */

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
                cur = ckc_clock_get_source(cur, ctrl.sel);
                depth++;
            }
        }
    }

    return rate;
}

int64_t ckc_clock_get_source_rate(const struct ckc_clock *clk, uint32_t sel)
{
    return ckc_clock_get_rate_for(ckc_clock_get_source(clk, sel), clk);
}

/* The nearest divider that does not divide by 1 makes the duty cycle. */
bool ckc_clock_has_even_duty(const struct ckc_clock *clk)
{
    const struct ckc_clock *cur = clk;
    struct ckc_ctrl ctrl;
    uint32_t depth = 0U;
    bool even = false;

    while ((cur != NULL) && (depth < CKC_TREE_DEPTH_MAX)) {
        if ((ckc_clock_get_type(cur) == CKC_CLK_TYPE_PLL) || ckc_clock_is_osc(cur)) {
            even = true;
            cur = NULL;
        } else {
            ckc_clock_read(cur, NULL, &ctrl);
            if (ctrl.div == 1U) {
                cur = ckc_clock_get_source(cur, ctrl.sel);
                depth++;
            } else {
                even = (ctrl.div != 0U) && ((ctrl.div % 2U) == 0U);
                cur = NULL;
            }
        }
    }

    return even;
}

/**
 * ckc_get_rate() - Get the current rate of a node
 * @node_id: Clock node
 * @rate: Rate in Hz
 *
 * Return: 0 or a negative error code.
 */
int ckc_get_rate(enum ckc_node_id node_id, int64_t *rate)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    int ret = 0;

    if (rate == NULL) {
        ret = -EINVAL;
    } else if (clk == NULL) {
        ret = -ENOENT;
    } else {
        *rate = ckc_clock_get_rate_for(clk, NULL);
    }

    return ret;
}

/* Parents */

/**
 * ckc_parent_to_rate_flags() - Get the rate flags that select a parent
 * @node_id: Clock node
 * @parent_id: Parent node
 * @flags: CKC_RATE_F_*; CKC_RATE_F_AUTO for a node without a source select
 *
 * Return: 0 or a negative error code.
 */
int ckc_parent_to_rate_flags(enum ckc_node_id node_id, enum ckc_node_id parent_id, uint32_t *flags)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    uint32_t sel;
    int ret;

    if (flags == NULL) {
        ret = -EINVAL;
    } else {
        *flags = CKC_RATE_F_AUTO;
        ret = -ENOENT;
        if ((clk != NULL) && (clk->num_parents != 0U)) {
            ret = ckc_clock_find_parent(clk, parent_id, &sel);
            if ((ret == 0) && (clk->num_parents > 1U)) {
                *flags = CKC_RATE_F_SRC_CLK(sel);
            }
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

/**
 * ckc_get_parent() - Get the current parent of a node
 * @node_id: Clock node
 * @parent_id: Current parent
 *
 * Return: 0 or a negative error code.
 */
int ckc_get_parent(enum ckc_node_id node_id, enum ckc_node_id *parent_id)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    uint32_t sel = 0U;
    int ret = 0;

    if (parent_id == NULL) {
        ret = -EINVAL;
    } else if ((clk == NULL) || (clk->num_parents == 0U)) {
        ret = -ENOENT;
    } else {
        if (clk->num_parents > 1U) {
            ret = ckc_mux_get_value(node_id, &sel);
        }
        if (ret == 0) {
            *parent_id = ckc_clock_get_parent(clk, sel);
            if (*parent_id == CKC_INVALID_NODE_ID) {
                ret = -ENODEV;
            }
        }
    }

    return ret;
}

/* -ERANGE means that the list does not fit; the count stays as it is then. */
static int ckc_clock_list_parents(const struct ckc_clock *clk, enum ckc_node_id *parent_ids,
                                  uint16_t max_parents, uint16_t *num_parents)
{
    enum ckc_node_id parent_id;
    uint16_t count = 0U;
    uint32_t sel;
    int ret = 0;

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
    if (ret == 0) {
        *num_parents = count;
    }

    return ret;
}

/**
 * ckc_get_possible_parents() - List the parents a node can select
 * @node_id: Clock node
 * @parent_ids: Parents
 * @max_parents: Number of entries in @parent_ids
 * @num_parents: Number of entries written
 *
 * Return: 0, -ERANGE if @parent_ids is too short, or another negative error code.
 */
int ckc_get_possible_parents(enum ckc_node_id node_id, enum ckc_node_id *parent_ids,
                             uint16_t max_parents, uint16_t *num_parents)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    int ret;

    if ((parent_ids == NULL) || (num_parents == NULL)) {
        ret = -EINVAL;
    } else {
        *num_parents = 0U;
        if (max_parents == 0U) {
            ret = -ERANGE;
        } else if ((clk == NULL) || (clk->num_parents == 0U)) {
            ret = -ENOENT;
        } else {
            ret = ckc_clock_list_parents(clk, parent_ids, max_parents, num_parents);
        }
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

/**
 * ckc_get_enable() - Tell whether a node is on
 * @node_id: Clock node
 * @enable: true while the node is on
 *
 * Return: 0 or a negative error code.
 */
int ckc_get_enable(enum ckc_node_id node_id, bool *enable)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    struct ckc_ctrl ctrl;
    int ret = 0;

    if (enable == NULL) {
        ret = -EINVAL;
    } else if (clk == NULL) {
        ret = -ENOENT;
    } else if (ckc_clock_is_osc(clk)) {
        *enable = ckc_osc_get_enable(clk);
    } else if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_PLL) {
        *enable = ckc_pll_clk_get_enable(clk);
    } else if (ckc_clock_is_ctrl(clk)) {
        ckc_ctrl_read(clk, &ctrl);
        *enable = ctrl.en;
    } else {
        ret = ckc_gate_get_enable(node_id, enable);
    }

    return ret;
}

int ckc_target_gate_set_enable(enum ckc_node_id node_id, bool enable)
{
    const struct ckc_clock *clk = ckc_clock_get_typed(node_id, CKC_CLK_TYPE_GATE);

    return (clk != NULL) ? ckc_periph_set_enable(clk, enable) : -ENOENT;
}

/**
 * ckc_gate_get_enable() - Tell whether a clock gate is open
 * @node_id: Gate node
 * @enable: true while the clock passes
 *
 * Return: 0 or a negative error code.
 */
int ckc_gate_get_enable(enum ckc_node_id node_id, bool *enable)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    bool is_gate;
    int ret = 0;

    if (enable == NULL) {
        ret = -EINVAL;
    } else if (clk == NULL) {
        ret = -ENOENT;
    } else {
        is_gate = (ckc_clock_get_type(clk) == CKC_CLK_TYPE_GATE);
        *enable = is_gate ? ckc_periph_get_enable(clk) : true;
    }

    return ret;
}

/* Source select and divider */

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

/**
 * ckc_mux_get_value() - Read the source select of a node
 * @node_id: Clock node with a source select
 * @value: Source select
 *
 * Return: 0 or a negative error code.
 */
int ckc_mux_get_value(enum ckc_node_id node_id, uint32_t *value)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    struct ckc_ctrl ctrl;
    int ret = 0;

    if (value == NULL) {
        ret = -EINVAL;
    } else if ((clk == NULL) || (clk->num_parents <= 1U)) {
        ret = -ENOENT;
    } else {
        ckc_ctrl_read(clk, &ctrl);
        *value = ctrl.sel;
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

/**
 * ckc_div_get_value() - Read the divider field of a node
 * @node_id: Clock node with a divider
 * @value: Divider field; the source is divided by @value + 1
 *
 * Return: 0 or a negative error code.
 */
int ckc_div_get_value(enum ckc_node_id node_id, uint32_t *value)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    struct ckc_ctrl ctrl;
    int ret = 0;

    if (value == NULL) {
        ret = -EINVAL;
    } else if (!ckc_clock_has_divider(clk)) {
        ret = -ENOENT;
    } else {
        ckc_ctrl_read(clk, &ctrl);
        if (ctrl.div != 0U) {
            *value = ctrl.div - 1U;
        } else {
            ret = -ENODATA;
        }
    }

    return ret;
}
