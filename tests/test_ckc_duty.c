// SPDX-License-Identifier: BSD-3-Clause
/* CKC_RATE_F_EVEN_DIV at every clock of the chip: the clock is high for half of its cycle. */

#include "ckc.h"
#include "ckc_ctrl.h"
#include "ckc_osc.h"
#include "ckc_sim.h"
#include "test.h"

#define ARRAY_LEN(array) (sizeof(array) / sizeof((array)[0]))

/* Odd multiples of 1 MHz need odd divisors at the PLLs below. */
static const int64_t rates[] = { 1000000,  7000000,   20000000,  31000000,  60000000,
                                 91000000, 100000000, 210000000, 420000000, 1260000000 };

static bool is_root(const struct ckc_clock *clk)
{
    return clk->type == CKC_CLK_TYPE_PLL || ckc_clock_is_osc(clk);
}

/* Everything that can run does, and no PLL is at a power of 2 of XIN. */
static void start_roots(void)
{
    int64_t max;
    int id;

    for (id = 0; id < NUM_CKC_NODE; id++) {
        if (ckc_clock_get((enum ckc_node_id)id) &&
            ckc_clock_is_osc(ckc_clock_get((enum ckc_node_id)id))) {
            (void)ckc_set_rate((enum ckc_node_id)id, 27000000, 0);
            (void)ckc_set_enable((enum ckc_node_id)id, true);
        }
    }
    for (id = 0; id < NUM_CKC_NODE; id++) {
        /* a PLL with one rate, or of other software, takes no request */
        if (!ckc_pll_get_max_rate((enum ckc_node_id)id, &max) &&
            !ckc_set_rate((enum ckc_node_id)id, max > 1260000000 ? 1260000000 : max, 0)) {
            CHECK_EQ(ckc_set_enable((enum ckc_node_id)id, true), 0);
        }
    }
}

/* Clocks that a PLL runs from: they may not change while it runs. */
static bool feeds_pll[NUM_CKC_NODE];

static void find_pll_inputs(void)
{
    const struct ckc_clock *clk;
    enum ckc_node_id parent_id;
    bool again = true;
    uint32_t sel;
    int id;

    while (again) {
        again = false;
        for (id = 0; id < NUM_CKC_NODE; id++) {
            clk = ckc_clock_get((enum ckc_node_id)id);
            if (!clk || (clk->type != CKC_CLK_TYPE_PLL && !feeds_pll[id])) {
                continue;
            }
            for (sel = 0; sel < clk->num_parents; sel++) {
                parent_id = ckc_clock_get_parent(clk, sel);
                if (parent_id != CKC_INVALID_NODE_ID && !feeds_pll[parent_id]) {
                    feeds_pll[parent_id] = true;
                    again = true;
                }
            }
        }
    }
}

static uint32_t get_div(const struct ckc_clock *clk)
{
    struct ckc_ctrl ctrl = { .div = 1 };

    if (ckc_clock_is_ctrl(clk)) {
        ckc_ctrl_read(clk, &ctrl);
    }

    return ctrl.div;
}

/* NULL behind a PLL or an oscillator */
static const struct ckc_clock *get_input(const struct ckc_clock *clk)
{
    enum ckc_node_id parent_id = CKC_INVALID_NODE_ID;

    if (is_root(clk)) {
        return NULL;
    }
    CHECK_EQ(ckc_get_parent((enum ckc_node_id)(clk - ckc_clock_table), &parent_id), 0);

    return ckc_clock_get(parent_id);
}

static bool is_even(const struct ckc_clock *clk)
{
    const struct ckc_clock *input = get_input(clk);
    uint32_t div = input ? get_div(clk) : 2;

    return div == 1 ? is_even(input) : div % 2 == 0;
}

/* No smaller divisor would do for the source that the driver took. */
static void check_best_div(const struct ckc_clock *clk, int64_t limit)
{
    const struct ckc_clock *input = get_input(clk);
    struct ckc_ctrl ctrl;
    int64_t src_rate;
    uint32_t i;

    if (!input || !ckc_clock_is_ctrl(clk)) {
        return;
    }
    ckc_ctrl_read(clk, &ctrl);
    src_rate = ckc_clock_get_source_rate(clk, ctrl.sel);
    for (i = 1; i < ctrl.div; i++) {
        if (ckc_ctrl_can_divide(clk, i) && (i == 1 ? is_even(input) : i % 2 == 0)) {
            CHECK_EQ(src_rate / i > limit, true);
        }
    }
}

int main(void)
{
    const struct ckc_clock *clk;
    struct ckc_rate_request request;
    enum ckc_node_id node_id;
    uint32_t num_changed = 0;
    uint32_t num = 0;
    int64_t limit;
    int64_t plain;
    int64_t rate;
    bool odd;
    uint32_t i;
    int ret;
    int id;

    ckc_init();
    start_roots();
    find_pll_inputs();

    for (id = 0; id < NUM_CKC_NODE; id++) {
        node_id = (enum ckc_node_id)id;
        clk = ckc_clock_get(node_id);
        if (!clk || is_root(clk) || feeds_pll[id]) {
            continue;
        }
        for (i = 0; i < ARRAY_LEN(rates); i++) {
            odd = !ckc_set_rate(node_id, rates[i], 0) && !is_even(clk);
            CHECK_EQ(ckc_get_rate(node_id, &plain), 0);

            request.rate = rates[i];
            ret = ckc_determine_rate(node_id, &request, CKC_RATE_F_EVEN_DIV);
            if (!ret && ckc_set_rate(node_id, rates[i], CKC_RATE_F_EVEN_DIV) == -EOPNOTSUPP) {
                /* a clock whose source is chosen once after the power is on */
                continue;
            }
            CHECK_EQ(ckc_set_rate(node_id, rates[i], CKC_RATE_F_EVEN_DIV), ret);
            if (ret) {
                continue;
            }
            CHECK_EQ(ckc_get_rate(node_id, &rate), 0);
            CHECK_EQ(rate, request.rate);
            CHECK_EQ(is_even(clk), true);
            CHECK_EQ(rate > 0 && rate <= rates[i], true);
            limit = ckc_clock_is_ctrl(clk) ? ckc_ctrl_get_max_rate(clk) : INT64_MAX;
            check_best_div(clk, rates[i] < limit ? rates[i] : limit);
            num_changed += odd;
            num++;
        }
    }

    /* the check must not pass because nothing was changed */
    CHECK_EQ(num > 100, true);
    CHECK_EQ(num_changed > 10, true);
    printf("%u rates, %u with an odd divisor before\n", (unsigned)num, (unsigned)num_changed);

    /* the flags do not get into each other's way */
    CHECK_EQ(CKC_RATE_F_EVEN_DIV & (CKC_RATE_F_FIXED | CKC_RATE_F_SRC_CLK_MASK), 0);
    CHECK_EQ(ckc_sim_take_fault() == NULL, true);

    return test_result();
}
