// SPDX-License-Identifier: BSD-3-Clause
/* STM32MP23/25 clock setup and register dump of the tool API. */

#define TEST_RATE_STEP 4 /* 64 MHz / 2^24 */

#include <string.h>

#include "ckc_tool.h"
#include "test_sim.h"

#define NUM_WRITES 64U

static struct ckc_tool_reg_write writes[NUM_WRITES];

/* The dumped writes, given to a chip after power-on, lead to the same rate. */
static void check_dump(enum ckc_node_id node_id)
{
    int64_t rate = get_rate(node_id);
    uint32_t count = 0;
    char text[160];
    uint32_t i;

    CHECK_OK(ckc_dump_node_regs(node_id, CKC_MMIO_PATH_SYSTEM, writes, NUM_WRITES, &count));

    ckc_sim_reset();
    for (i = 0; i < count; i++) {
        CHECK_OK(ckc_write_sfr(writes[i].block_id, writes[i].offset, writes[i].value));
        CHECK_EQ(ckc_format_reg_detail(&writes[i], text, sizeof(text)), 0);
        CHECK_EQ(text[0] != '\0', true);
    }
    CHECK_EQ(get_rate(node_id), rate);
}

static void test_setup(void)
{
    static const struct {
        enum ckc_node_id clk;
        int64_t rate;
        enum ckc_node_id pll;
    } setups[] = {
        { CKC_PLL1, 1200000000, CKC_PLL1 },
        { CKC_PLL2, 600000000, CKC_PLL2 },
        { CKC_PLL7, 196608000, CKC_PLL7 },
        { CKC_CPU1, 1200000000, CKC_PLL1 },
        { CKC_CPU1, 64000000, CKC_INVALID_NODE_ID },
        { CKC_ICN_HS_MCU, 400000000, CKC_PLL4 },
        { CKC_ICN_LS_MCU, 200000000, CKC_PLL4 },
        { CKC_ICN_APB4, 100000000, CKC_PLL4 },
        { CKC_ICN_APB1, 32000000, CKC_INVALID_NODE_ID },
        { CKC_KER_TIMG1, 200000000, CKC_PLL4 },
        { CKC_KER_LTDC, 148500000, CKC_PLL4 },
        { CKC_KER_SDMMC1, 200000000, CKC_PLL4 },
        { CKC_KER_SAI1_MDF1, 49152000, CKC_PLL4 },
        { CKC_PERIPH_USART2, 100000000, CKC_PLL4 },
        { CKC_PERIPH_TIM2, 200000000, CKC_PLL4 },
        { CKC_PERIPH_I2C1, 64000000, CKC_INVALID_NODE_ID },
        { CKC_MCO1, 25000000, CKC_PLL4 },
    };
    enum ckc_node_id pll_id;
    uint32_t i;

    for (i = 0; i < sizeof(setups) / sizeof(setups[0]); i++) {
        ckc_sim_reset();
        CHECK_OK(ckc_setup_clock(setups[i].clk, setups[i].rate, &pll_id));
        if (setups[i].clk >= CKC_PERIPH_DDRCP || setups[i].clk == CKC_MCO1) {
            CHECK_OK(ckc_set_enable(setups[i].clk, true));
        }
        CHECK_RATE(setups[i].clk, setups[i].rate);
        CHECK_EQ(pll_id, setups[i].pll);
        check_dump(setups[i].clk);
    }
}

/* Without an exact PLL rate, a faster PLL is only worth it when the clock comes closer. */
static void test_setup_inexact(void)
{
    enum ckc_node_id pll_id;
    int64_t rate;

    ckc_sim_reset();
    CHECK_OK(ckc_setup_clock(CKC_KER_SAI1_MDF1, 24576001, &pll_id));
    CHECK_RATE(CKC_KER_SAI1_MDF1, 24576001);

    ckc_sim_reset();
    CHECK_OK(ckc_setup_clock(CKC_KER_SAI1_MDF1, 33333333, &pll_id));
    CHECK_RATE(CKC_KER_SAI1_MDF1, 33333333);
    CHECK_OK(ckc_get_rate(pll_id, &rate));
    CHECK_EQ(rate < 40000000, true);
}

/* A clock in use is not disturbed: the next one gets the next PLL. */
static void test_setup_shared(void)
{
    enum ckc_node_id pll_id;

    ckc_sim_reset();
    CHECK_OK(ckc_set_enable(CKC_HSE, true));
    CHECK_OK(ckc_set_parent(CKC_PLL5_REF, CKC_HSE));

    CHECK_OK(ckc_setup_clock(CKC_ICN_HS_MCU, 400000000, &pll_id));
    CHECK_EQ(pll_id, CKC_PLL4);
    CHECK_OK(ckc_setup_clock(CKC_KER_OSPI1, 133000000, &pll_id));
    CHECK_EQ(pll_id, CKC_PLL5);
    CHECK_OK(ckc_setup_clock(CKC_KER_SDMMC2, 200000000, &pll_id));
    CHECK_EQ(pll_id, CKC_PLL4);
    CHECK_OK(ckc_setup_clock(CKC_KER_OSPI1, 125000000, &pll_id));
    CHECK_RATE(CKC_KER_OSPI1, 125000000);
    CHECK_RATE(CKC_ICN_HS_MCU, 400000000);
    CHECK_RATE(CKC_KER_SDMMC2, 200000000);
    CHECK_EQ(ckc_setup_clock(CKC_PLL4, 1000000000, &pll_id), -EBUSY);
    CHECK_EQ(ckc_setup_clock(CKC_KER_OSPI1, 134000000, &pll_id), -EPERM);
    CHECK_NO_FAULT();
}

/* When every PLL has a user, the clock gets the best rate there is. */
static void test_setup_all_busy(void)
{
    static const enum ckc_node_id users[] = {
        CKC_KER_OSPI1, CKC_KER_OSPI2, CKC_KER_FMC, CKC_KER_SDMMC1, CKC_KER_SDMMC2,
    };
    enum ckc_node_id pll_id;
    uint32_t i;

    ckc_sim_reset();
    for (i = 0; i < 5; i++) {
        CHECK_OK(ckc_setup_pll_then_leaf((enum ckc_node_id)(CKC_PLL4 + i), 800000000, users[i],
                                         100000000));
    }
    CHECK_OK(ckc_setup_clock(CKC_KER_ETH2, 125000000, &pll_id));
    CHECK_RATE(CKC_KER_ETH2, 114285714);
    for (i = 0; i < 5; i++) {
        CHECK_RATE(users[i], 100000000);
    }
}

/* PLL1 changes behind the back of CPU1. */
static void test_setup_running_cpu(void)
{
    enum ckc_node_id pll_id;

    ckc_sim_reset();
    CHECK_OK(ckc_setup_clock(CKC_CPU1, 1200000000, &pll_id));
    CHECK_OK(ckc_setup_clock(CKC_PLL1, 600000000, &pll_id));
    CHECK_RATE(CKC_CPU1, 600000000);
    CHECK_OK(ckc_setup_clock(CKC_CPU1, 1000000000, &pll_id));
    CHECK_RATE(CKC_CPU1, 1000000000);
    CHECK_EQ(ckc_setup_clock(CKC_CPU1, 1200000001, &pll_id), -EPERM);
    check_dump(CKC_CPU1);
}

static void test_setup_pll_then_leaf(void)
{
    ckc_sim_reset();
    CHECK_OK(ckc_setup_pll_then_leaf(CKC_PLL6, 500000000, CKC_KER_ETH1_ETHSW, 125000000));
    CHECK_RATE(CKC_KER_ETH1_ETHSW, 125000000);
    CHECK_OK(ckc_setup_pll_then_leaf(CKC_PLL6, 1000000000, CKC_KER_ETH1_ETHSW, 125000000));
    CHECK_RATE(CKC_KER_ETH1_ETHSW, 125000000);
    CHECK_OK(ckc_setup_pll_then_leaf(CKC_PLL4, 1200000000, CKC_ICN_APB3, 50000000));
    CHECK_RATE(CKC_ICN_APB3, 50000000);
    CHECK_RATE(CKC_ICN_HS_MCU, 400000000);
    CHECK_OK(ckc_setup_pll_then_leaf(CKC_PLL1, 1000000000, CKC_CPU1, 1000000000));
    CHECK_RATE(CKC_CPU1, 1000000000);
    CHECK_EQ(ckc_setup_pll_then_leaf(CKC_PLL2, 600000000, CKC_KER_ETH1_ETHSW, 125000000), -ENODEV);
    CHECK_EQ(ckc_setup_pll_then_leaf(CKC_CPU1, 600000000, CKC_KER_ETH1_ETHSW, 125000000), -ENOENT);

    /* the rate of a running user must not change */
    CHECK_EQ(ckc_setup_pll_then_leaf(CKC_PLL6, 600000000, CKC_KER_ETH2, 100000000), -EBUSY);
    CHECK_RATE(CKC_KER_ETH1_ETHSW, 125000000);
    CHECK_NO_FAULT();
}

/* Settings with registers of their own */
static void test_dump_details(void)
{
    ckc_sim_reset();
    CHECK_OK(ckc_set_enable(CKC_HSE, true));
    CHECK_OK(ckc_set_enable(CKC_MSI, true));
    CHECK_OK(ckc_set_rate(CKC_MSI, 16000000, 0));
    CHECK_OK(ckc_set_parent(CKC_PLL8_REF, CKC_MSI));
    CHECK_OK(ckc_set_rate(CKC_PLL8, 1000000000, 0));
    CHECK_OK(ckc_set_enable(CKC_PLL8, true));
    CHECK_OK(ckc_pll_set_sscg(CKC_PLL8, 1000, 0));
    CHECK_OK(ckc_set_rate(CKC_KER_LTDC, 100000000, 0));
    check_dump(CKC_KER_LTDC);

    CHECK_OK(ckc_set_enable(CKC_HSE, true));
    CHECK_OK(ckc_set_rate(CKC_HSE_RTC, 1000000, 0));
    CHECK_OK(ckc_set_parent(CKC_RTC_SEL, CKC_HSE_RTC));
    CHECK_OK(ckc_set_enable(CKC_RTC_SEL, true));
    CHECK_OK(ckc_set_enable(CKC_PERIPH_RTC, true));
    check_dump(CKC_PERIPH_RTC);

    ckc_sim_reset();
    CHECK_OK(ckc_set_enable(CKC_LSE, true));
    CHECK_OK(ckc_set_parent(CKC_RTC_SEL, CKC_LSE));
    CHECK_OK(ckc_set_enable(CKC_RTC_SEL, true));
    check_dump(CKC_RTC_SEL);

    CHECK_OK(ckc_set_enable(CKC_LSE, true));
    CHECK_OK(ckc_set_parent(CKC_CPU3_SYSTICK, CKC_LSE));
    check_dump(CKC_CPU3_SYSTICK);
}

/* Every node can be dumped, and the full count is known when the array is too small. */
static void test_dump(void)
{
    uint32_t num_empty = 0;
    uint32_t count;
    uint32_t full;
    uint32_t id;

    for (id = 0; id < (uint32_t)NUM_CKC_NODE; id++) {
        ckc_sim_reset();
        if (ckc_dump_node_regs((enum ckc_node_id)id, CKC_MMIO_PATH_SECURE, writes, NUM_WRITES,
                               &full)) {
            num_empty++;
            continue;
        }
        CHECK_EQ(writes[0].phys_addr >= 0x54200000, true);
        CHECK_EQ(ckc_dump_node_regs((enum ckc_node_id)id, CKC_MMIO_PATH_SECURE, writes, 0, &count),
                 -ERANGE);
        CHECK_EQ(count, full);
        CHECK_NO_FAULT();
    }

    /* the HSI and its copy, two inputs, DSI from a PHY without a node, the RTC without a source */
    CHECK_EQ(num_empty, 7);
    CHECK_EQ(ckc_dump_node_regs(CKC_CPU1, CKC_NUM_MMIO_PATH, writes, NUM_WRITES, &count), -EINVAL);
}

/* The dump switches a clock on that is off. */
static void test_dump_enables(void)
{
    uint32_t count = 0;
    char text[160];

    ckc_sim_reset();
    CHECK_EQ(is_enabled(CKC_PERIPH_SDMMC1), false);
    CHECK_OK(ckc_dump_node_regs(CKC_PERIPH_SDMMC1, CKC_MMIO_PATH_SYSTEM, writes, NUM_WRITES,
                                &count));
    CHECK_EQ(writes[count - 1].node_id, CKC_PERIPH_SDMMC1);
    CHECK_EQ(ckc_format_reg_detail(&writes[count - 1], text, sizeof(text)), 0);
    CHECK_EQ(strcmp(text, "enable=1"), 0);
}

int main(void)
{
    ckc_init();

    test_setup();
    test_setup_inexact();
    test_setup_shared();
    test_setup_all_busy();
    test_setup_running_cpu();
    test_setup_pll_then_leaf();
    test_dump_details();
    test_dump();
    test_dump_enables();

    return test_result();
}
