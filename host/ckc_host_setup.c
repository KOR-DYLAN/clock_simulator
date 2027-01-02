// SPDX-License-Identifier: BSD-3-Clause
/* Clock setup of the tool API: what the chips share. */

#include "ckc_host_setup.h"
#include "ckc_ctrl.h"
#include "ckc_target.h"

#define CKC_SETUP_WALK_LIMIT 10U

/* Larger divisors are only useful with a slow source. */
#define CKC_SETUP_DIV_MAX 256U

bool ckc_setup_is_pll(enum ckc_node_id node_id)
{
    return ckc_clock_get_typed(node_id, CKC_CLK_TYPE_PLL) != NULL;
}

bool ckc_setup_is_on(enum ckc_node_id node_id)
{
    bool enable;

    return !ckc_target_get_enable(node_id, &enable) && enable;
}

bool ckc_setup_uses(enum ckc_node_id node_id, enum ckc_node_id parent_id)
{
    enum ckc_node_id cur_id;

    return !ckc_target_get_parent(node_id, &cur_id) && cur_id == parent_id;
}

enum ckc_node_id ckc_setup_find_pll(enum ckc_node_id node_id)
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

bool ckc_setup_pll_has_users(enum ckc_node_id pll_id, enum ckc_node_id node_id,
                             enum ckc_node_id other_id, bool (*is_idle)(enum ckc_node_id node_id))
{
    enum ckc_node_id cur_id;
    uint32_t id;

    if (!ckc_setup_is_on(pll_id)) {
        return false;
    }

    for (id = 0; id < (uint32_t)NUM_CKC_NODE; id++) {
        cur_id = (enum ckc_node_id)id;
        if (cur_id != node_id && cur_id != other_id && ckc_setup_uses(cur_id, pll_id) &&
            ckc_setup_is_on(cur_id) && !(is_idle && is_idle(cur_id))) {
            return true;
        }
    }

    return false;
}

bool ckc_setup_pll_is_shared(enum ckc_node_id pll_id, enum ckc_node_id node_id,
                             enum ckc_node_id other_id)
{
    return ckc_setup_pll_has_users(pll_id, node_id, other_id, NULL);
}

bool ckc_setup_is_reachable(enum ckc_node_id node_id, int64_t rate)
{
    struct ckc_rate_request request = { .rate = rate };

    return !ckc_target_determine_rate(node_id, &request, CKC_RATE_F_AUTO) && request.rate == rate;
}

/* PLL rate that a divisor of the clock brings closest to rate */
static bool ckc_setup_calc_pll_rate(const struct ckc_clock *clk, int64_t rate,
                                    const struct ckc_setup_ops *ops,
                                    struct ckc_setup_choice *choice)
{
    struct ckc_rate_request request;
    int64_t best_error = 0;
    int64_t max_rate;
    int64_t error;
    uint32_t div;

    choice->pll_rate = 0;
    choice->exact = false;
    if (ckc_pll_get_max_rate(choice->pll_id, &max_rate)) {
        return false;
    }
    if (ops->max_rate && ops->max_rate < max_rate) {
        max_rate = ops->max_rate;
    }

    for (div = 1; div <= CKC_SETUP_DIV_MAX && rate * div <= max_rate; div++) {
        request.rate = rate * div;
        if (!ckc_ctrl_can_divide(clk, div) ||
            ckc_target_determine_rate(choice->pll_id, &request, 0)) {
            continue;
        }

        /* in whole Hz behind the divisor: less than that is not worth a faster PLL */
        error = request.rate / div - rate;
        error = error < 0 ? -error : error;
        if (!choice->pll_rate || error < best_error || (ops->fastest && error == best_error)) {
            choice->pll_rate = rate * div;
            best_error = error;
        }
        if (!best_error && !ops->fastest) {
            break;
        }
    }
    choice->error = best_error;
    choice->exact = !best_error;

    return choice->pll_rate > 0;
}

int ckc_setup_choose_pll(enum ckc_node_id node_id, int64_t rate, const struct ckc_setup_ops *ops,
                         struct ckc_setup_choice *best)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    struct ckc_setup_choice cur;
    uint32_t running;

    *best = (struct ckc_setup_choice){ .pll_id = CKC_INVALID_NODE_ID };

    for (running = 0; running < 2 && !best->exact; running++) {
        for (cur.sel = 0; cur.sel < clk->num_parents && !best->exact; cur.sel++) {
            cur.pll_id = ckc_clock_get_parent(clk, cur.sel);
            if (!ckc_setup_is_pll(cur.pll_id) || ckc_setup_is_on(cur.pll_id) != (running == 1) ||
                ckc_setup_pll_has_users(cur.pll_id, node_id, CKC_INVALID_NODE_ID, ops->is_idle) ||
                ops->prepare(cur.pll_id, node_id)) {
                continue;
            }
            if (ckc_setup_calc_pll_rate(clk, rate, ops, &cur) &&
                (best->pll_id == CKC_INVALID_NODE_ID || cur.exact ||
                 (ops->closest && cur.error < best->error))) {
                *best = cur;
            }
        }
    }

    return best->pll_id != CKC_INVALID_NODE_ID ? 0 : -ENODEV;
}
