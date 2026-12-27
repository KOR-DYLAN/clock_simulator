// SPDX-License-Identifier: BSD-3-Clause
/*
 * STM32MP23/25 clock setup of the tool API.
 *
 * Chooses a source for a clock and programs the PLL and the dividers on its path. A PLL that
 * another running clock uses keeps its rate. PLLs keep their reference clock, which is switched on.
 */

#include "ckc_clock.h"
#include "ckc_target.h"
#include "ckc_target_ctrl.h"
#include "ckc_tool_internal.h"

#define CKC_SETUP_WALK_LIMIT 10U

/* Divisors of a channel that are tried with a PLL; more is only useful with a slow source. */
#define CKC_SETUP_DIV_MAX 256U

/* PLL and its rate for a clock */
struct ckc_setup_choice {
    enum ckc_node_id pll_id;
    uint32_t sel;
    int64_t pll_rate;
    bool exact;
};

static bool ckc_setup_is_pll(enum ckc_node_id node_id)
{
    return ckc_clock_get_typed(node_id, CKC_CLK_TYPE_PLL) != NULL;
}

static bool ckc_setup_is_channel(enum ckc_node_id node_id)
{
    return ckc_clock_get_typed(node_id, CKC_CLK_TYPE_CHANNEL) != NULL;
}

static bool ckc_setup_is_on(enum ckc_node_id node_id)
{
    bool enable;

    return !ckc_target_get_enable(node_id, &enable) && enable;
}

static bool ckc_setup_uses(enum ckc_node_id node_id, enum ckc_node_id parent_id)
{
    enum ckc_node_id cur_id;

    return !ckc_target_get_parent(node_id, &cur_id) && cur_id == parent_id;
}

/* PLL that feeds the clock now, or CKC_INVALID_NODE_ID */
static enum ckc_node_id ckc_setup_find_pll(enum ckc_node_id node_id)
{
    uint32_t depth;

    for (depth = 0; depth < CKC_SETUP_WALK_LIMIT; depth++) {
        if (ckc_setup_is_pll(node_id)) {
            return node_id;
        }
        if (ckc_target_get_parent(node_id, &node_id)) {
            break;
        }
    }

    return CKC_INVALID_NODE_ID;
}

/*
 * Clock whose setting gives the rate of the node: a peripheral has the rate of its source, and a
 * source select passes on the rate of its channel.
 */
static enum ckc_node_id ckc_setup_find_ctrl(enum ckc_node_id node_id)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    enum ckc_node_id parent_id;

    while (clk) {
        if (clk->type == CKC_CLK_TYPE_GATE || clk->type == CKC_CLK_TYPE_LINK) {
            node_id = ckc_clock_get_parent(clk, 0);
        } else if (clk->type == CKC_CLK_TYPE_MUX && clk->sfr_type != CKC_MUX_CPU1 &&
                   !ckc_target_get_parent(node_id, &parent_id) &&
                   ckc_setup_is_channel(parent_id)) {
            node_id = parent_id;
        } else {
            break;
        }
        clk = ckc_clock_get(node_id);
    }

    return node_id;
}

/* Does a running clock other than node_id take the PLL? */
static bool ckc_setup_pll_is_shared(enum ckc_node_id pll_id, enum ckc_node_id node_id)
{
    uint32_t id;

    if (!ckc_setup_is_on(pll_id)) {
        return false;
    }

    for (id = 0; id < (uint32_t)NUM_CKC_NODE; id++) {
        if (id != (uint32_t)node_id && ckc_setup_is_on((enum ckc_node_id)id) &&
            ckc_setup_uses((enum ckc_node_id)id, pll_id)) {
            return true;
        }
    }

    return false;
}

static int ckc_setup_start_ref(enum ckc_node_id pll_id)
{
    enum ckc_node_id osc_id;
    int ret;

    ret = ckc_target_get_parent(ckc_clock_get_parent(ckc_clock_get(pll_id), 0), &osc_id);

    return ret ? ret : ckc_target_set_enable(osc_id, true);
}

static int ckc_setup_program_pll(enum ckc_node_id pll_id, int64_t rate)
{
    int ret;

    ret = ckc_setup_start_ref(pll_id);
    ret = ret ? ret : ckc_target_set_rate(pll_id, rate, 0);

    return ret ? ret : ckc_target_set_enable(pll_id, true);
}

/*
 * PLL1 may stop only while CPU1 runs from the clock of the RCC. CPU1 returns to PLL1 afterwards,
 * also with a rate it did not ask for.
 */
static int ckc_setup_program_pll1(int64_t rate)
{
    bool feeds_cpu = ckc_setup_uses(CKC_CPU1, CKC_PLL1);
    int ret;

    ret = feeds_cpu ? ckc_target_set_enable(CKC_CPU1_EXT2F, true) : 0;
    ret = ret || !feeds_cpu ? ret : ckc_target_set_parent(CKC_CPU1, CKC_CPU1_EXT);
    ret = ret ? ret : ckc_setup_program_pll(CKC_PLL1, rate);

    return ret || !feeds_cpu ? ret : ckc_target_set_parent(CKC_CPU1, CKC_PLL1);
}

/* Slowest PLL rate that a divisor of the clock brings to rate, an exact one if there is any */
static bool ckc_setup_calc_pll_rate(const struct ckc_clock *clk, enum ckc_node_id pll_id,
                                    int64_t rate, struct ckc_setup_choice *choice)
{
    struct ckc_rate_request request;
    int64_t max_rate;
    uint32_t div;

    choice->pll_rate = 0;
    choice->exact = false;
    if (ckc_pll_get_max_rate(pll_id, &max_rate)) {
        return false;
    }

    for (div = 1; div <= CKC_SETUP_DIV_MAX && rate * div <= max_rate && !choice->exact; div++) {
        request.rate = rate * div;
        if (!ckc_ctrl_has_div(clk, div) || ckc_target_determine_rate(pll_id, &request, 0)) {
            continue;
        }
        choice->exact = request.rate == rate * div;
        if (choice->exact || !choice->pll_rate) {
            choice->pll_rate = rate * div;
        }
    }

    return choice->pll_rate > 0;
}

/* A PLL that is off comes first, then one that runs for nobody else. */
static int ckc_setup_choose_pll(enum ckc_node_id node_id, int64_t rate,
                                struct ckc_setup_choice *best)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    struct ckc_setup_choice cur;
    uint32_t running;

    *best = (struct ckc_setup_choice){ .pll_id = CKC_INVALID_NODE_ID };

    for (running = 0; running < 2 && !best->exact; running++) {
        for (cur.sel = 0; cur.sel < clk->num_parents && !best->exact; cur.sel++) {
            cur.pll_id = ckc_clock_get_parent(clk, cur.sel);
            if (!ckc_setup_is_pll(cur.pll_id) ||
                ckc_setup_is_on(cur.pll_id) != (running == 1) ||
                ckc_setup_pll_is_shared(cur.pll_id, node_id) || ckc_setup_start_ref(cur.pll_id)) {
                continue;
            }
            if (ckc_setup_calc_pll_rate(clk, cur.pll_id, rate, &cur) &&
                (best->pll_id == CKC_INVALID_NODE_ID || cur.exact)) {
                *best = cur;
            }
        }
    }

    return best->pll_id != CKC_INVALID_NODE_ID ? 0 : -ENODEV;
}

static bool ckc_setup_is_reachable(enum ckc_node_id node_id, int64_t rate)
{
    struct ckc_rate_request request = { .rate = rate };

    return !ckc_target_determine_rate(node_id, &request, CKC_RATE_F_AUTO) && request.rate == rate;
}

/* The channel waits on the HSI while its PLL changes; every channel accepts the HSI. */
static int ckc_setup_channel(enum ckc_node_id node_id, int64_t rate)
{
    struct ckc_setup_choice choice;
    int ret;

    if (rate <= 0 || rate > ckc_ctrl_get_max_rate(ckc_clock_get(node_id))) {
        return -EPERM;
    }
    if (ckc_setup_is_reachable(node_id, rate) || ckc_setup_choose_pll(node_id, rate, &choice)) {
        ret = ckc_target_set_rate(node_id, rate, CKC_RATE_F_AUTO);
        return ret ? ret : ckc_target_set_enable(node_id, true);
    }

    ret = ckc_setup_is_on(choice.pll_id) && ckc_setup_uses(node_id, choice.pll_id)
              ? ckc_target_set_parent(node_id, CKC_HSI)
              : 0;
    ret = ret ? ret : ckc_setup_program_pll(choice.pll_id, choice.pll_rate);
    ret = ret ? ret : ckc_target_set_rate(node_id, rate, CKC_RATE_F_SRC_CLK(choice.sel));

    return ret ? ret : ckc_target_set_enable(node_id, true);
}

static int ckc_setup_cpu1(int64_t rate)
{
    int ret;

    if (rate <= 0 || rate > CKC_CPU1_MAX_RATE) {
        return -EPERM;
    }
    if (!ckc_setup_is_reachable(CKC_CPU1, rate)) {
        ret = ckc_setup_program_pll1(rate);
        if (ret) {
            return ret;
        }
    }

    return ckc_target_set_rate(CKC_CPU1, rate, CKC_RATE_F_AUTO);
}

/* Highest rate for the parent from which its child still gets rate by a division by 2^n */
static int64_t ckc_setup_calc_bus_rate(enum ckc_node_id parent_id, int64_t rate)
{
    int64_t max_rate = ckc_ctrl_get_max_rate(ckc_clock_get(parent_id));

    while (rate * 2 <= max_rate) {
        rate *= 2;
    }

    return rate;
}

/*
 * Bus and timer clocks: when the dividers cannot make the rate from the current source, the clocks
 * above change too, and all other buses with them. pll_id is the source to take, or
 * CKC_INVALID_NODE_ID for any.
 */
static int ckc_setup_bus(enum ckc_node_id node_id, enum ckc_node_id pll_id, int64_t rate)
{
    enum ckc_node_id parent_id = ckc_clock_get_parent(ckc_clock_get(node_id), 0);
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    int64_t bus_rate;
    uint32_t sel;
    int ret;

    if (rate <= 0 || rate > ckc_ctrl_get_max_rate(clk)) {
        return -EPERM;
    }

    if (node_id == CKC_ICN_HS_MCU) {
        if (pll_id == CKC_INVALID_NODE_ID) {
            return ckc_setup_channel(node_id, rate);
        }
        ret = ckc_clock_find_parent(clk, pll_id, &sel);
        return ret ? ret : ckc_target_set_rate(node_id, rate, CKC_RATE_F_SRC_CLK(sel));
    }

    if (pll_id != CKC_INVALID_NODE_ID || !ckc_setup_is_reachable(node_id, rate)) {
        bus_rate = ckc_setup_calc_bus_rate(parent_id, rate);

        /* the timers divide by no more than their APB does */
        if (clk->sfr_type == CKC_DIV_TIMG) {
            bus_rate = rate;
        }
        ret = ckc_setup_bus(parent_id, pll_id, bus_rate);
        if (ret) {
            return ret;
        }
    }

    return ckc_target_set_rate(node_id, rate, CKC_RATE_F_AUTO);
}

static bool ckc_setup_is_bus(const struct ckc_clock *clk)
{
    return clk->type == CKC_CLK_TYPE_DIV &&
           (clk->sfr_type == CKC_DIV_LSMCU || clk->sfr_type == CKC_DIV_APB ||
            clk->sfr_type == CKC_DIV_TIMG);
}

int ckc_target_setup_clock(enum ckc_node_id node_id, int64_t rate, enum ckc_node_id *pll_id)
{
    const struct ckc_clock *clk;
    int ret;

    *pll_id = CKC_INVALID_NODE_ID;

    node_id = ckc_setup_find_ctrl(node_id);
    clk = ckc_clock_get(node_id);
    if (!clk) {
        return -ENOENT;
    }

    if (node_id == CKC_PLL1) {
        ret = ckc_setup_program_pll1(rate);
    } else if (clk->type == CKC_CLK_TYPE_PLL) {
        ret = ckc_setup_pll_is_shared(node_id, CKC_INVALID_NODE_ID)
                  ? -EBUSY
                  : ckc_setup_program_pll(node_id, rate);
    } else if (node_id == CKC_CPU1) {
        ret = ckc_setup_cpu1(rate);
    } else if (clk->type == CKC_CLK_TYPE_CHANNEL) {
        ret = ckc_setup_channel(node_id, rate);
    } else if (ckc_setup_is_bus(clk)) {
        ret = ckc_setup_bus(node_id, CKC_INVALID_NODE_ID, rate);
    } else {
        return ckc_target_set_rate(node_id, rate, 0);
    }
    if (ret) {
        return ret;
    }

    *pll_id = ckc_setup_find_pll(node_id);

    return 0;
}

/* -ENODEV when the PLL is no source of the clock */
static int ckc_setup_select_pll(enum ckc_node_id node_id, enum ckc_node_id pll_id, int64_t rate)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    uint32_t sel;
    int ret;

    if (node_id == pll_id) {
        return 0;
    }
    if (ckc_setup_is_bus(clk)) {
        return ckc_setup_bus(node_id, pll_id, rate);
    }

    ret = ckc_clock_is_ctrl(clk) ? ckc_clock_find_parent(clk, pll_id, &sel) : -ENODEV;
    ret = ret ? ret : ckc_target_set_rate(node_id, rate, CKC_RATE_F_SRC_CLK(sel));

    return ret || !ckc_setup_is_channel(node_id) ? ret : ckc_target_set_enable(node_id, true);
}

int ckc_target_setup_pll_then_leaf(enum ckc_node_id pll_id, int64_t pll_rate,
                                   enum ckc_node_id leaf_id, int64_t leaf_rate)
{
    enum ckc_node_id node_id = ckc_setup_find_ctrl(leaf_id);
    int ret;

    if (!ckc_clock_get(node_id) || !ckc_setup_is_pll(pll_id)) {
        return -ENOENT;
    }
    if (pll_id != CKC_PLL1 && ckc_setup_pll_is_shared(pll_id, node_id)) {
        return -EBUSY;
    }

    /* the clock itself must not run from the PLL while that changes */
    if (ckc_setup_is_channel(node_id) && ckc_setup_uses(node_id, pll_id)) {
        ret = ckc_target_set_parent(node_id, CKC_HSI);
        if (ret) {
            return ret;
        }
    }
    ret = pll_id == CKC_PLL1 ? ckc_setup_program_pll1(pll_rate)
                             : ckc_setup_program_pll(pll_id, pll_rate);

    return ret ? ret : ckc_setup_select_pll(node_id, pll_id, leaf_rate);
}
