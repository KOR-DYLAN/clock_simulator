// SPDX-License-Identifier: BSD-3-Clause
/* STM32MP23/25 clock driver with a clock that does not get ready. */

#define TEST_RATE_STEP 4 /* 64 MHz / 2^24 */

#include "test_sim.h"
#include "timeout.h"

#define SEL_PLL4 0U
#define SEL_HSI  5U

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

/* A PLL that does not lock is off again. */
static void check_pll_lock(enum ckc_node_id pll)
{
    CHECK_OK(ckc_set_rate(pll, 1200000000, 0));

    set_timeout(TIMEOUT_LOCK, 0);
    check_one_timeout(ckc_set_enable(pll, true), -ETIMEDOUT);
    CHECK_EQ(is_enabled(pll), false);
    CHECK_RATE(pll, 0);

    CHECK_OK(ckc_set_enable(pll, true));
    set_timeout(TIMEOUT_LOCK, 0);
    check_one_timeout(ckc_set_rate(pll, 800000000, 0), -ETIMEDOUT);
    CHECK_EQ(is_enabled(pll), false);

    /* one that does not stop keeps its setting */
    CHECK_OK(ckc_set_enable(pll, true));
    set_timeout(TIMEOUT_BUSY, 0);
    check_one_timeout(ckc_set_rate(pll, 1200000000, 0), -EBUSY);
    CHECK_OK(ckc_set_enable(pll, true));
    CHECK_RATE(pll, 800000000);
}

static void test_pll_lock(void)
{
    ckc_sim_reset();
    check_pll_lock(CKC_PLL4);
    check_pll_lock(CKC_PLL1);
}

static void test_oscillators(void)
{
    static const enum ckc_node_id oscs[] = { CKC_HSE, CKC_MSI, CKC_LSI };
    uint32_t i;

    ckc_sim_reset();
    for (i = 0; i < sizeof(oscs) / sizeof(oscs[0]); i++) {
        set_timeout(TIMEOUT_LOCK, 0);
        check_one_timeout(ckc_set_enable(oscs[i], true), -EBUSY);
        set_timeout(TIMEOUT_BUSY, 0);
        check_one_timeout(ckc_set_enable(oscs[i], false), -EBUSY);
    }

    /* a 32 kHz crystal gets more time */
    set_timeout(TIMEOUT_LOCK, 0);
    CHECK_EQ(ckc_set_enable(CKC_LSE, true), -EBUSY);
    CHECK_EQ(num_timeouts, 30);
    stop_timeouts();
}

/* A faster source comes only after the larger divider has been taken over. */
static void test_channel(void)
{
    ckc_sim_reset();
    CHECK_OK(ckc_set_rate(CKC_PLL4, 1200000000, 0));
    CHECK_OK(ckc_set_enable(CKC_PLL4, true));

    set_timeout(TIMEOUT_BUSY, 0);
    check_one_timeout(ckc_set_rate(CKC_KER_SDMMC1, 200000000, CKC_RATE_F_SRC_CLK(SEL_PLL4)),
                      -EBUSY);
    CHECK_EQ(get_mux(CKC_KER_SDMMC1), SEL_HSI);
    CHECK_EQ(get_div(CKC_KER_SDMMC1), 1);

    set_timeout(TIMEOUT_BUSY, 1);
    check_one_timeout(ckc_set_rate(CKC_KER_SDMMC1, 200000000, CKC_RATE_F_SRC_CLK(SEL_PLL4)),
                      -EBUSY);
    CHECK_EQ(get_mux(CKC_KER_SDMMC1), SEL_HSI);
    CHECK_EQ(get_div(CKC_KER_SDMMC1), 6);

    /* a smaller one is not written while the old source may still be there */
    CHECK_OK(ckc_set_rate(CKC_KER_SDMMC1, 200000000, CKC_RATE_F_SRC_CLK(SEL_PLL4)));
    set_timeout(TIMEOUT_BUSY, 0);
    check_one_timeout(ckc_set_rate(CKC_KER_SDMMC1, 64000000, CKC_RATE_F_SRC_CLK(SEL_HSI)), -EBUSY);
    CHECK_EQ(get_div(CKC_KER_SDMMC1), 6);
}

/* CKC_ICN_HS_MCU does not get faster while the divider behind it is not ready. */
static void test_buses(void)
{
    ckc_sim_reset();
    CHECK_OK(ckc_set_rate(CKC_PLL4, 1200000000, 0));
    CHECK_OK(ckc_set_enable(CKC_PLL4, true));

    set_timeout(TIMEOUT_LOCK, 0);
    check_one_timeout(ckc_set_rate(CKC_ICN_HS_MCU, 400000000, 0), -EBUSY);
    CHECK_RATE(CKC_ICN_HS_MCU, 64000000);

    set_timeout(TIMEOUT_LOCK, 0);
    check_one_timeout(ckc_set_rate(CKC_ICN_APB1, 8000000, 0), -EBUSY);
}

static void test_cpu1(void)
{
    ckc_sim_reset();
    CHECK_OK(ckc_set_rate(CKC_PLL1, 1200000000, 0));
    CHECK_OK(ckc_set_enable(CKC_PLL1, true));

    set_timeout(TIMEOUT_BUSY, 0);
    check_one_timeout(ckc_set_parent(CKC_CPU1, CKC_PLL1), -EBUSY);
    set_timeout(TIMEOUT_LOCK, 0);
    check_one_timeout(ckc_set_parent(CKC_CPU1, CKC_CPU1_EXT), -EBUSY);
    set_timeout(TIMEOUT_BUSY, 0);
    check_one_timeout(ckc_div_set_value(CKC_CPU1_EXT, 1), -EBUSY);
}

int main(void)
{
    ckc_init();

    test_pll_lock();
    test_oscillators();
    test_channel();
    test_buses();
    test_cpu1();

    return test_result();
}
