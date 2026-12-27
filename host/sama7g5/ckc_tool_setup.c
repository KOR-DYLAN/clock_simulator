// SPDX-License-Identifier: BSD-3-Clause
/*
 * SAMA7G5 clock setup of the tool API.
 *
 * Chooses a source for a clock and programs the PLL and the divider on its path. A PLL that another
 * running clock uses keeps its rate.
 */

#include "ckc_clock.h"
#include "ckc_target.h"
#include "ckc_target_ctrl.h"
#include "ckc_target_pll_spec.h"
#include "ckc_tool_internal.h"

#define CKC_SETUP_DIV_MAX    256U
#define CKC_SETUP_WALK_LIMIT 10U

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

static bool ckc_setup_is_on(enum ckc_node_id node_id)
{
    bool enable;

    return !ckc_target_get_enable(node_id, &enable) && enable;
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

/* Clock whose setting gives the rate of the node: a peripheral has the rate of its bus. */
static enum ckc_node_id ckc_setup_find_ctrl(enum ckc_node_id node_id)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);

    while (clk && (clk->type == CKC_CLK_TYPE_GATE || clk->type == CKC_CLK_TYPE_LINK)) {
        node_id = ckc_clock_get_parent(clk, 0);
        clk = ckc_clock_get(node_id);
    }

    return node_id;
}

/*
 * Does a running clock other than node_id take the PLL? The CPU clock does not count, because it
 * can wait on MAINCK, but MCK2 does while the PLL is on.
 */
static bool ckc_setup_pll_is_shared(enum ckc_node_id pll_id, enum ckc_node_id node_id)
{
    enum ckc_node_id parent_id;
    uint32_t id;

    if (!ckc_setup_is_on(pll_id)) {
        return false;
    }

    for (id = 0; id < (uint32_t)NUM_CKC_NODE; id++) {
        if (id != (uint32_t)node_id && id != (uint32_t)CKC_FCLK &&
            ckc_setup_is_on((enum ckc_node_id)id) &&
            !ckc_target_get_parent((enum ckc_node_id)id, &parent_id) && parent_id == pll_id) {
            return true;
        }
    }

    return false;
}

/* The audio and Ethernet PLLs take the main crystal, which is off after power-on. */
static int ckc_setup_start_ref(enum ckc_node_id pll_id)
{
    const struct ckc_clock *clk = ckc_clock_get(pll_id);

    if (ckc_clock_get_parent(clk, 0) != CKC_MAIN_XTAL) {
        return 0;
    }

    return ckc_target_set_enable(CKC_MAIN_XTAL, true);
}

/* A CPU clock from this PLL waits on MAINCK meanwhile and returns with its old divisor. */
static int ckc_setup_program_pll(enum ckc_node_id pll_id, int64_t rate)
{
    enum ckc_node_id cpu_src;
    int64_t pll_rate;
    uint32_t div = 0;
    uint32_t sel = 0;
    bool feeds_cpu;
    int ret;

    ret = ckc_setup_start_ref(pll_id);
    if (ret) {
        return ret;
    }

    feeds_cpu = !ckc_target_get_parent(CKC_FCLK, &cpu_src) && cpu_src == pll_id;
    if (feeds_cpu) {
        ret = ckc_target_mux_get_value(CKC_FCLK, &sel);
        ret = ret ? ret : ckc_target_div_get_value(CKC_FCLK, &div);
        ret = ret ? ret : ckc_target_set_parent(CKC_FCLK, CKC_MAINCK);
    }
    ret = ret ? ret : ckc_target_set_rate(pll_id, rate, 0);
    ret = ret ? ret : ckc_target_set_enable(pll_id, true);
    if (ret || !feeds_cpu) {
        return ret;
    }

    ret = ckc_target_get_rate(pll_id, &pll_rate);

    return ret ? ret
               : ckc_target_set_rate(CKC_FCLK, pll_rate / ((int64_t)div + 1),
                                     CKC_RATE_F_SRC_CLK(sel));
}

/* Highest PLL rate that a divisor of the clock brings to rate, an exact one if there is any */
static bool ckc_setup_calc_pll_rate(const struct ckc_clock *clk, enum ckc_node_id pll_id,
                                    int64_t rate, struct ckc_setup_choice *choice)
{
    struct ckc_rate_request request;
    int64_t max_rate = CKC_PLL_CORE_MAX;
    int64_t cand;
    uint32_t div;
    bool exact;

    choice->pll_rate = 0;
    choice->exact = false;
    if (clk->type != CKC_CLK_TYPE_PLL_IO && ckc_pll_get_max_rate(pll_id, &max_rate)) {
        return false;
    }

    for (div = 1; div <= CKC_SETUP_DIV_MAX && rate * div <= max_rate; div++) {
        cand = rate * div;
        request.rate = cand;
        if (!ckc_ctrl_has_div(clk, div) || ckc_target_determine_rate(pll_id, &request, 0)) {
            continue;
        }
        exact = request.rate == cand;
        if (exact || !choice->exact) {
            choice->pll_rate = cand;
            choice->exact = exact;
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
            if (node_id != CKC_FCLK && ckc_setup_find_pll(CKC_FCLK) == cur.pll_id) {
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

/* The pin output divides the core of its PLL, so any PLL rate with that core will do. */
static int ckc_setup_pll_io(enum ckc_node_id node_id, int64_t rate)
{
    enum ckc_node_id pll_id = ckc_clock_get_parent(ckc_clock_get(node_id), 0);
    union ckc_pll_config cfg;
    int64_t ref_rate;
    int64_t core;
    int64_t ratio;
    int ret;

    if (ckc_setup_pll_is_shared(pll_id, node_id)) {
        return -EBUSY;
    }
    ret = ckc_setup_start_ref(pll_id);
    ret = ret ? ret : ckc_target_get_rate(CKC_MAIN_XTAL, &ref_rate);
    if (ret) {
        return ret;
    }
    if (rate <= 0 || rate > CKC_PLL_IO_MAX || !ref_rate) {
        return -EPERM;
    }

    core = CKC_PLL_CORE_MAX / rate;
    core = rate * (core < CKC_PLL_DIV_MAX ? core : CKC_PLL_DIV_MAX);
    ratio = (core << CKC_PLL_FRAC_BITS) / ref_rate;

    ret = ckc_pll_get_config(pll_id, &cfg);
    if (ret) {
        return ret;
    }
    cfg.fracpll.mul = (uint16_t)(ratio >> CKC_PLL_FRAC_BITS);
    cfg.fracpll.frac = ratio & CKC_PLL_FRAC_MAX;
    cfg.fracpll.div = (uint16_t)((core + CKC_PLL_AUDIO_MAX - 1) / CKC_PLL_AUDIO_MAX);
    cfg.fracpll.spread_en = 0;

    ret = ckc_pll_set_config(pll_id, &cfg);
    ret = ret ? ret : ckc_target_set_enable(pll_id, true);

    return ret ? ret : ckc_target_set_rate(node_id, rate, 0);
}

static int ckc_setup_ctrl(enum ckc_node_id node_id, int64_t rate)
{
    struct ckc_setup_choice choice;
    int ret;

    if (rate <= 0 || rate > ckc_ctrl_get_max_rate(ckc_clock_get(node_id))) {
        return -EPERM;
    }
    if (ckc_setup_is_reachable(node_id, rate) || ckc_setup_choose_pll(node_id, rate, &choice)) {
        return ckc_target_set_rate(node_id, rate, CKC_RATE_F_AUTO);
    }

    if (node_id == CKC_FCLK && ckc_setup_find_pll(node_id) == choice.pll_id) {
        ret = ckc_target_set_parent(node_id, CKC_MAINCK);
        if (ret) {
            return ret;
        }
    }
    ret = ckc_setup_program_pll(choice.pll_id, choice.pll_rate);

    return ret ? ret : ckc_target_set_rate(node_id, rate, CKC_RATE_F_SRC_CLK(choice.sel));
}

/* MCK0 divides the CPU clock, which is set to the highest rate that fits. */
static int ckc_setup_mck0(int64_t rate)
{
    const struct ckc_clock *clk = ckc_clock_get(CKC_MCK0);
    uint32_t div;
    int ret;

    if (rate <= 0 || rate > ckc_ctrl_get_max_rate(clk)) {
        return -EPERM;
    }
    if (!ckc_setup_is_reachable(CKC_MCK0, rate)) {
        div = (uint32_t)(ckc_ctrl_get_max_rate(ckc_clock_get(CKC_FCLK)) / rate);
        div = div < CKC_SETUP_DIV_MAX ? div : CKC_SETUP_DIV_MAX;
        while (!ckc_ctrl_has_div(clk, div)) {
            div--;
        }
        ret = ckc_setup_ctrl(CKC_FCLK, rate * div);
        if (ret) {
            return ret;
        }
    }

    return ckc_target_set_rate(CKC_MCK0, rate, 0);
}

/* A peripheral gets its clock only while the bus clock behind it is on. */
static int ckc_setup_start_bus(enum ckc_node_id node_id, enum ckc_node_id ctrl_id)
{
    if (node_id == ctrl_id || !ckc_clock_get_typed(ctrl_id, CKC_CLK_TYPE_MCK)) {
        return 0;
    }

    return ckc_target_set_enable(ctrl_id, true);
}

int ckc_target_setup_clock(enum ckc_node_id node_id, int64_t rate, enum ckc_node_id *pll_id)
{
    enum ckc_node_id leaf_id = node_id;
    const struct ckc_clock *clk;
    int ret;

    *pll_id = CKC_INVALID_NODE_ID;

    node_id = ckc_setup_find_ctrl(leaf_id);
    clk = ckc_clock_get(node_id);
    if (!clk) {
        return -ENOENT;
    }

    if (clk->type == CKC_CLK_TYPE_PLL) {
        ret = ckc_setup_pll_is_shared(node_id, CKC_MCK2) ? -EBUSY
                                                         : ckc_setup_program_pll(node_id, rate);
    } else if (clk->type == CKC_CLK_TYPE_PLL_IO) {
        ret = ckc_setup_is_reachable(node_id, rate) ? ckc_target_set_rate(node_id, rate, 0)
                                                    : ckc_setup_pll_io(node_id, rate);
    } else if (node_id == CKC_MCK0) {
        ret = ckc_setup_mck0(rate);
    } else if (ckc_clock_is_ctrl(clk)) {
        ret = ckc_setup_ctrl(node_id, rate);
    } else {
        return ckc_target_set_rate(node_id, rate, 0);
    }
    ret = ret ? ret : ckc_setup_start_bus(leaf_id, node_id);
    if (ret) {
        return ret;
    }

    *pll_id = ckc_setup_find_pll(node_id);

    return 0;
}

/* Is the PLL a source of the clock, directly or through the CPU clock and MCK0? */
static int ckc_setup_select_pll(enum ckc_node_id node_id, enum ckc_node_id pll_id, int64_t rate)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    int64_t pll_rate;
    uint32_t sel;
    int ret;

    if (node_id == pll_id) {
        return 0;
    }
    if (!ckc_clock_is_ctrl(clk)) {
        return -ENODEV;
    }

    if (!ckc_clock_find_parent(clk, pll_id, &sel)) {
        return ckc_target_set_rate(node_id, rate,
                                   clk->num_parents > 1 ? CKC_RATE_F_SRC_CLK(sel) : 0);
    }
    if (node_id == CKC_MCK0) {
        ret = ckc_target_get_rate(pll_id, &pll_rate);
        ret = ret ? ret : ckc_setup_select_pll(CKC_FCLK, pll_id, pll_rate);
        return ret ? ret : ckc_target_set_rate(node_id, rate, 0);
    }

    return -ENODEV;
}

int ckc_target_setup_pll_then_leaf(enum ckc_node_id pll_id, int64_t pll_rate,
                                   enum ckc_node_id leaf_id, int64_t leaf_rate)
{
    enum ckc_node_id node_id = ckc_setup_find_ctrl(leaf_id);
    int ret;

    if (!ckc_clock_get(node_id) || !ckc_setup_is_pll(pll_id)) {
        return -ENOENT;
    }
    if (ckc_setup_pll_is_shared(pll_id, node_id == pll_id ? CKC_MCK2 : node_id)) {
        return -EBUSY;
    }

    ret = ckc_setup_program_pll(pll_id, pll_rate);

    ret = ret ? ret : ckc_setup_select_pll(node_id, pll_id, leaf_rate);

    return ret ? ret : ckc_setup_start_bus(leaf_id, node_id);
}
