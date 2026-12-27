// SPDX-License-Identifier: BSD-3-Clause
/* SAMA7G5 clock driver with a clock that does not get ready. */

#define TEST_RATE_STEP 12 /* 50 MHz / 2^22 */

#include "test_sim.h"
#include "timeout.h"

#define SEL_FCLK_MAINCK 1U
#define SEL_FCLK_CPUPLL 2U
#define SEL_MAINCK      2U
#define SEL_SYSPLL      5U

static void stop_timeouts(void)
{
    set_timeout(TIMEOUT_NONE, 0);
}

static void check_one_timeout(int ret, int expected)
{
    CHECK_EQ(ret, expected);
    CHECK_EQ(num_timeouts, 1);
    CHECK_NO_FAULT();
    stop_timeouts();
}

static void test_pll_lock(void)
{
    ckc_sim_reset();
    CHECK_OK(ckc_set_rate(CKC_SYSPLL, 400000000, 0));

    /* a PLL that does not lock is off again */
    set_timeout(TIMEOUT_LOCK, 0);
    check_one_timeout(ckc_set_enable(CKC_SYSPLL, true), -ETIMEDOUT);
    CHECK_EQ(is_enabled(CKC_SYSPLL), false);
    CHECK_RATE(CKC_SYSPLL, 0);

    CHECK_OK(ckc_set_enable(CKC_SYSPLL, true));
    set_timeout(TIMEOUT_LOCK, 0);
    check_one_timeout(ckc_set_rate(CKC_SYSPLL, 300000000, 0), -ETIMEDOUT);
    CHECK_OK(ckc_set_rate(CKC_SYSPLL, 400000000, 0));
    CHECK_RATE(CKC_SYSPLL, 400000000);
}

static void test_oscillator(void)
{
    ckc_sim_reset();

    set_timeout(TIMEOUT_LOCK, 0);
    check_one_timeout(ckc_set_enable(CKC_MAIN_XTAL, true), -EBUSY);
    CHECK_EQ(get_mux(CKC_MAINCK), 0);

    CHECK_OK(ckc_set_enable(CKC_MAIN_XTAL, true));
    set_timeout(TIMEOUT_LOCK, 0);
    check_one_timeout(ckc_set_parent(CKC_MAINCK, CKC_MAIN_XTAL), -EBUSY);
}

/* The change of the CPU clock ends at the field that is not taken over; no limit is exceeded. */
static void test_cpu(void)
{
    int skip;

    for (skip = 0; skip < 2; skip++) {
        ckc_sim_reset();
        CHECK_OK(ckc_set_rate(CKC_CPUPLL, 996000000, 0));
        CHECK_OK(ckc_set_enable(CKC_CPUPLL, true));

        set_timeout(TIMEOUT_LOCK, skip);
        check_one_timeout(
            ckc_set_rate(CKC_FCLK, 996000000, CKC_RATE_F_SRC_CLK(SEL_FCLK_CPUPLL)), -EBUSY);
        CHECK_EQ(get_mux(CKC_FCLK), skip ? SEL_FCLK_CPUPLL : SEL_FCLK_MAINCK);
        CHECK_EQ(get_rate(CKC_MCK0) <= 200000000, true);

        CHECK_OK(ckc_set_rate(CKC_FCLK, 996000000, CKC_RATE_F_SRC_CLK(SEL_FCLK_CPUPLL)));
        CHECK_RATE(CKC_FCLK, 996000000);
    }
}

/* A faster CPU clock changes the prescaler before the source, a slower one after it. */
static void test_cpu_order(void)
{
    ckc_sim_reset();
    CHECK_OK(ckc_set_rate(CKC_CPUPLL, 600000000, 0));
    CHECK_OK(ckc_set_enable(CKC_CPUPLL, true));
    CHECK_OK(ckc_div_set_value(CKC_MCK0, 4));
    CHECK_OK(ckc_set_rate(CKC_FCLK, 3000000, CKC_RATE_F_SRC_CLK(SEL_FCLK_MAINCK)));

    set_timeout(TIMEOUT_LOCK, 0);
    check_one_timeout(ckc_set_rate(CKC_FCLK, 300000000, CKC_RATE_F_SRC_CLK(SEL_FCLK_CPUPLL)),
                      -EBUSY);
    CHECK_EQ(get_mux(CKC_FCLK), SEL_FCLK_MAINCK);
    CHECK_EQ(get_div(CKC_FCLK), 2);

    CHECK_OK(ckc_set_rate(CKC_FCLK, 300000000, CKC_RATE_F_SRC_CLK(SEL_FCLK_CPUPLL)));
    set_timeout(TIMEOUT_LOCK, 0);
    check_one_timeout(ckc_set_rate(CKC_FCLK, 3000000, CKC_RATE_F_SRC_CLK(SEL_FCLK_MAINCK)),
                      -EBUSY);
    CHECK_EQ(get_mux(CKC_FCLK), SEL_FCLK_MAINCK);
    CHECK_EQ(get_div(CKC_FCLK), 2);
}

/* The second of divisor and source is not written when the first one is not taken over. */
static void test_mck(void)
{
    ckc_sim_reset();
    CHECK_OK(ckc_set_rate(CKC_SYSPLL, 400000000, 0));
    CHECK_OK(ckc_set_enable(CKC_SYSPLL, true));
    CHECK_OK(ckc_set_rate(CKC_MCK1, 12000000, CKC_RATE_F_SRC_CLK(SEL_MAINCK)));

    set_timeout(TIMEOUT_LOCK, 0);
    check_one_timeout(ckc_set_enable(CKC_MCK1, true), -EBUSY);

    set_timeout(TIMEOUT_LOCK, 0);
    check_one_timeout(ckc_set_rate(CKC_MCK1, 100000000, CKC_RATE_F_SRC_CLK(SEL_SYSPLL)), -EBUSY);
    CHECK_EQ(get_mux(CKC_MCK1), SEL_MAINCK);
    CHECK_EQ(get_div(CKC_MCK1), 4);

    CHECK_OK(ckc_set_rate(CKC_MCK1, 100000000, CKC_RATE_F_SRC_CLK(SEL_SYSPLL)));
    set_timeout(TIMEOUT_LOCK, 0);
    check_one_timeout(ckc_set_rate(CKC_MCK1, 12000000, CKC_RATE_F_SRC_CLK(SEL_MAINCK)), -EBUSY);
    CHECK_EQ(get_div(CKC_MCK1), 4);
}

static void test_outputs(void)
{
    ckc_sim_reset();

    set_timeout(TIMEOUT_LOCK, 0);
    check_one_timeout(ckc_set_enable(CKC_PCK0, true), -EBUSY);
    set_timeout(TIMEOUT_LOCK, 0);
    check_one_timeout(ckc_set_enable(CKC_GCLK_FLEXCOM0, true), -EBUSY);
}

int main(void)
{
    ckc_init();

    test_pll_lock();
    test_oscillator();
    test_cpu();
    test_cpu_order();
    test_mck();
    test_outputs();

    return test_result();
}
