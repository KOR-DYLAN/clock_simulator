// SPDX-License-Identifier: BSD-3-Clause
/* Choice of a source and a divisor for a clock that implements ckc_ctrl.h. */

#include "ckc_ctrl.h"

static int64_t ckc_min_rate(int64_t a, int64_t b)
{
    return (a < b) ? a : b;
}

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

uint32_t ckc_ctrl_keep_duty(const struct ckc_clock *clk, uint32_t div, bool src_even,
                            uint32_t flags)
{
    uint32_t max_div = ckc_ctrl_get_max_div(clk);
    uint32_t cur = div;

    if (((flags & CKC_RATE_F_EVEN_DIV) != 0U) && ((cur != 1U) || !src_even)) {
        while ((cur % 2U) != 0U) {
            cur = (cur < max_div) ? ckc_ctrl_round_div(clk, cur + 1U) : 0U;
        }
    }

    return cur;
}

/*
 * Take a source as the choice when it gives a higher rate, or the same one as the current source.
 * The result tells whether the source runs.
 */
static bool ckc_ctrl_try_source(const struct ckc_clock *clk, uint32_t sel, int64_t limit,
                                uint32_t flags, const struct ckc_ctrl *ctrl,
                                struct ckc_ctrl_choice *choice)
{
    const struct ckc_clock *src = ckc_clock_get_source(clk, sel);
    struct ckc_ctrl_choice cur = { .sel = sel };

    cur.src_rate = ckc_clock_get_source_rate(clk, sel);
    if (cur.src_rate != 0) {
        cur.div = ckc_ctrl_find_div(clk, cur.src_rate, limit);
        cur.div = ckc_ctrl_keep_duty(clk, cur.div, ckc_clock_has_even_duty(src), flags);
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
int ckc_ctrl_find_rate(const struct ckc_clock *clk, int64_t rate, uint32_t flags,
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
                if (ckc_ctrl_try_source(clk, sel, limit, flags, ctrl, choice)) {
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

int ckc_ctrl_change(const struct ckc_clock *clk, const struct ckc_ctrl *old,
                    const struct ckc_ctrl_choice *choice)
{
    bool same = (choice->sel == old->sel) && (choice->div == old->div);

    return same ? 0 : ckc_ctrl_set(clk, old, choice);
}

int ckc_ctrl_determine_rate(const struct ckc_clock *clk, struct ckc_rate_request *request,
                            uint32_t flags)
{
    struct ckc_ctrl_choice choice;
    struct ckc_ctrl ctrl;
    int ret;

    ret = ckc_ctrl_find_rate(clk, request->rate, flags, &ctrl, &choice);
    if (ret == 0) {
        request->rate = choice.rate;
        request->best_parent_id = ckc_clock_get_parent(clk, choice.sel);
        request->best_parent_rate = choice.src_rate;
    }

    return ret;
}

int ckc_ctrl_set_rate(const struct ckc_clock *clk, int64_t rate, uint32_t flags)
{
    struct ckc_ctrl_choice choice;
    struct ckc_ctrl ctrl;
    int ret;

    ret = ckc_ctrl_find_rate(clk, rate, flags, &ctrl, &choice);

    return (ret != 0) ? ret : ckc_ctrl_change(clk, &ctrl, &choice);
}

int ckc_ctrl_change_checked(const struct ckc_clock *clk, const struct ckc_ctrl *old,
                            struct ckc_ctrl_choice *choice)
{
    choice->rate = choice->src_rate / (int64_t)choice->div;

    return (choice->rate > ckc_ctrl_get_max_rate(clk)) ? -EPERM : ckc_ctrl_change(clk, old, choice);
}

/*
 * The clock keeps its rate on the new source, or takes the next lower one, or the lowest possible
 * one if that is still higher. A clock without a rate keeps its divisor, unless the clock would be
 * too fast with it.
 */
uint32_t ckc_ctrl_find_mux_div(const struct ckc_clock *clk, const struct ckc_ctrl *old,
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
