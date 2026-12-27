// SPDX-License-Identifier: BSD-3-Clause
/* SAMA7G5 clock setup and register dump of the tool API. */

#define TEST_RATE_STEP 12 /* 50 MHz / 2^22 */

#include "ckc_tool.h"
#include "test_sim.h"

#define NUM_WRITES 64U

static struct ckc_tool_reg_write writes[NUM_WRITES];

/* The dumped writes, given to a chip after power-on, lead to the same rate. */
static void check_dump(enum ckc_node_id node_id)
{
    int64_t rate = get_rate(node_id);
    uint32_t count = 0;
    char text[96];
    uint32_t i;

    CHECK_OK(ckc_dump_node_regs(node_id, CKC_MMIO_PATH_SYSTEM, writes, NUM_WRITES, &count));

    ckc_sim_reset();
    for (i = 0; i < count; i++) {
        CHECK_OK(ckc_write_sfr(writes[i].block_id, writes[i].offset, writes[i].value));
        CHECK_EQ(ckc_format_reg_detail(&writes[i], text, sizeof(text)), 0);
        CHECK_EQ(text[0] != '\0', true);
    }
    CHECK_EQ(get_rate(node_id), rate);
    CHECK_EQ(is_enabled(node_id), true);
}

static void test_setup(void)
{
    static const struct {
        enum ckc_node_id clk;
        int64_t rate;
        enum ckc_node_id pll;
    } setups[] = {
        { CKC_CPUPLL, 800000000, CKC_CPUPLL },
        { CKC_ETHPLL, 125000000, CKC_ETHPLL },
        { CKC_FCLK, 800000000, CKC_CPUPLL },
        { CKC_MCK0, 200000000, CKC_CPUPLL },
        { CKC_MCK0, 12000000, CKC_INVALID_NODE_ID },
        { CKC_MCK1, 200000000, CKC_SYSPLL },
        { CKC_MCK2, 533000000, CKC_DDRPLL },
        { CKC_MCK3, 266000000, CKC_SYSPLL },
        { CKC_MCK4, 400000000, CKC_SYSPLL },
        { CKC_PERIPH_UHPHS, 200000000, CKC_SYSPLL },
        { CKC_GCLK_FLEXCOM0, 48000000, CKC_SYSPLL },
        { CKC_GCLK_I2SMCC0, 12288000, CKC_SYSPLL },
        { CKC_PCK0, 12000000, CKC_INVALID_NODE_ID },
        { CKC_PCK3, 25000000, CKC_SYSPLL },
        { CKC_AUDIOPLL_IO, 24576000, CKC_AUDIOPLL },
    };
    enum ckc_node_id pll_id;
    uint32_t i;

    for (i = 0; i < sizeof(setups) / sizeof(setups[0]); i++) {
        ckc_sim_reset();
        CHECK_OK(ckc_setup_clock(setups[i].clk, setups[i].rate, &pll_id));
        CHECK_RATE(setups[i].clk, setups[i].rate);
        CHECK_EQ(pll_id, setups[i].pll);
        check_dump(setups[i].clk);
    }
}

/* The fastest PLL rate that a divisor brings to 48 MHz: 8 * 48, below the limit of 416 MHz */
static void test_setup_pll_rate(void)
{
    enum ckc_node_id pll_id;

    ckc_sim_reset();
    CHECK_OK(ckc_setup_clock(CKC_GCLK_FLEXCOM0, 48000000, &pll_id));
    CHECK_RATE(CKC_SYSPLL, 384000000);
}

/* A PLL that feeds the CPU is changed behind the back of the CPU. */
static void test_setup_running_cpu(void)
{
    enum ckc_node_id pll_id;

    ckc_sim_reset();
    CHECK_OK(ckc_setup_clock(CKC_FCLK, 1000000000, &pll_id));
    CHECK_OK(ckc_setup_clock(CKC_CPUPLL, 600000000, &pll_id));
    CHECK_RATE(CKC_FCLK, 600000000);
    CHECK_OK(ckc_setup_clock(CKC_FCLK, 900000000, &pll_id));
    CHECK_RATE(CKC_FCLK, 900000000);
    check_dump(CKC_MCK0);
}

static void test_setup_pll_then_leaf(void)
{
    ckc_sim_reset();
    CHECK_OK(ckc_setup_pll_then_leaf(CKC_SYSPLL, 400000000, CKC_MCK1, 200000000));
    CHECK_RATE(CKC_MCK1, 200000000);
    CHECK_OK(ckc_setup_pll_then_leaf(CKC_CPUPLL, 1000000000, CKC_MCK0, 200000000));
    CHECK_RATE(CKC_MCK0, 200000000);
    CHECK_RATE(CKC_MCK1, 200000000);
    CHECK_EQ(ckc_setup_pll_then_leaf(CKC_ETHPLL, 125000000, CKC_MCK1, 125000000), -ENODEV);
    CHECK_EQ(ckc_setup_pll_then_leaf(CKC_MCK0, 125000000, CKC_MCK1, 125000000), -ENOENT);

    /* the rate of a running user must not change */
    CHECK_OK(ckc_set_enable(CKC_MCK1, true));
    CHECK_EQ(ckc_setup_pll_then_leaf(CKC_SYSPLL, 300000000, CKC_MCK4, 300000000), -EBUSY);
    CHECK_RATE(CKC_SYSPLL, 400000000);
    CHECK_NO_FAULT();
}

/* Every node can be dumped, and the full count is known when the array is too small. */
static void test_dump(void)
{
    uint32_t count;
    uint32_t full;
    uint32_t id;

    for (id = 0; id < (uint32_t)NUM_CKC_NODE; id++) {
        ckc_sim_reset();
        if (ckc_dump_node_regs((enum ckc_node_id)id, CKC_MMIO_PATH_SYSTEM, writes, NUM_WRITES,
                               &full)) {
            CHECK_EQ(id == CKC_SLOW_RC || id == CKC_XTAL32K || id == CKC_MAIN_RC, true);
            continue;
        }
        CHECK_EQ(ckc_dump_node_regs((enum ckc_node_id)id, CKC_MMIO_PATH_SYSTEM, writes, 0, &count),
                 -ERANGE);
        CHECK_EQ(count, full);
        CHECK_NO_FAULT();
    }
    CHECK_EQ(ckc_dump_node_regs(CKC_MCK0, CKC_NUM_MMIO_PATH, writes, NUM_WRITES, &count), -EINVAL);
}

int main(void)
{
    ckc_init();

    test_setup();
    test_setup_pll_rate();
    test_setup_running_cpu();
    test_setup_pll_then_leaf();
    test_dump();

    return test_result();
}
