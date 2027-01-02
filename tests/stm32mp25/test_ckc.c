// SPDX-License-Identifier: BSD-3-Clause
/* STM32MP23/25 clock driver tests against the register model, which checks the rules of the RCC. */

#define TEST_RATE_STEP 4 /* 64 MHz / 2^24 */

#include "ckc_mmio.h"
#include "ckc_sim_backup.h"
#include "ckc_target_offset.h"
#include "test_sim.h"

#define HSI_RATE 64000000
#define HSE_RATE 40000000

/* Source select values of the channels */
#define SEL_PLL4  0U
#define SEL_PLL5  1U
#define SEL_HSI   5U
#define SEL_HSE   6U
#define SEL_LSE   14U

#define ARRAY_LEN(array) ((uint32_t)(sizeof(array) / sizeof((array)[0])))

static uint32_t read_rcc(uint32_t offset)
{
    return ckc_mmio_read32(ckc_mmio_get_base(RCC__SFR) + offset);
}

static uint32_t read_ssc(uint32_t offset)
{
    return ckc_mmio_read32(ckc_mmio_get_base(SSC__SFR) + offset);
}

static void start_hse(void)
{
    ckc_sim_reset();
    CHECK_OK(ckc_set_enable(CKC_HSE, true));
}

/* PLL on the HSE */
static void start_hse_pll(enum ckc_node_id ref, enum ckc_node_id pll, int64_t rate)
{
    CHECK_OK(ckc_set_parent(ref, CKC_HSE));
    start_pll(pll, rate);
}

static void test_power_on(void)
{
    uint32_t id;

    ckc_sim_reset();

    CHECK_RATE(CKC_HSI, HSI_RATE);
    CHECK_RATE(CKC_CPU1, HSI_RATE);
    CHECK_RATE(CKC_ICN_HS_MCU, HSI_RATE);
    CHECK_RATE(CKC_ICN_LS_MCU, HSI_RATE);
    CHECK_RATE(CKC_ICN_APB4, HSI_RATE);
    CHECK_RATE(CKC_KER_TIMG1, HSI_RATE);
    CHECK_RATE(CKC_PLL1, 0);
    CHECK_RATE(CKC_PLL4, 0);
    CHECK_RATE(CKC_PLL3, HSI_RATE); /* passes its reference on */
    CHECK_EQ(is_enabled(CKC_HSI), true);
    CHECK_EQ(is_enabled(CKC_HSE), false);
    CHECK_EQ(is_enabled(CKC_LSI), false);
    CHECK_EQ(is_enabled(CKC_PERIPH_USART2), false);
    CHECK_EQ(is_enabled(CKC_PERIPH_RETRAM), true);

    for (id = CKC_ICN_HS_MCU; id <= CKC_CPU1_EXT2F; id++) {
        CHECK_RATE((enum ckc_node_id)id, HSI_RATE);
        CHECK_EQ(is_enabled((enum ckc_node_id)id), true);
    }
    CHECK_NO_FAULT();
}

static void test_oscillators(void)
{
    static const enum ckc_node_id oscs[] = { CKC_HSE, CKC_MSI, CKC_LSI, CKC_LSE };
    struct ckc_rate_request request = { .rate = 8000000 };
    uint32_t i;

    ckc_sim_reset();

    for (i = 0; i < ARRAY_LEN(oscs); i++) {
        CHECK_EQ(is_enabled(oscs[i]), false);
        CHECK_OK(ckc_set_enable(oscs[i], true));
        CHECK_EQ(is_enabled(oscs[i]), true);
    }
    CHECK_EQ(read_rcc(RCC_OCENSETR), RCC_OCEN_HSION | RCC_OCEN_HSEON);
    CHECK_EQ(read_rcc(RCC_BDCR), 0x20 | RCC_BDCR_LSEON | RCC_BDCR_LSERDY | RCC_BDCR_LSION |
                                     RCC_BDCR_LSIRDY);
    for (i = 0; i < ARRAY_LEN(oscs); i++) {
        CHECK_OK(ckc_set_enable(oscs[i], false));
        CHECK_EQ(is_enabled(oscs[i]), false);
    }
    CHECK_EQ(is_enabled(CKC_HSI), true);

    CHECK_RATE(CKC_MSI, 4000000);
    CHECK_OK(ckc_set_rate(CKC_MSI, 16000000, 0));
    CHECK_RATE(CKC_MSI, 16000000);
    CHECK_EQ(ckc_set_rate(CKC_MSI, 8000000, 0), -ERANGE);
    CHECK_OK(ckc_set_rate(CKC_MSI, 4000000, 0));
    CHECK_RATE(CKC_MSI, 4000000);

    CHECK_EQ(ckc_determine_rate(CKC_MSI, &request, 0), -ERANGE);
    CHECK_EQ(ckc_determine_rate(CKC_HSE, &request, 0), -ERANGE);
    CHECK_EQ(ckc_set_rate(CKC_HSE, 15999999, 0), -ERANGE);
    CHECK_EQ(ckc_set_rate(CKC_HSE, 48000001, 0), -ERANGE);
    CHECK_OK(ckc_set_rate(CKC_HSE, 24000000, 0));
    CHECK_RATE(CKC_HSE, 24000000);
    CHECK_RATE(CKC_HSE_KER, 0);
    CHECK_OK(ckc_set_rate(CKC_HSE, HSE_RATE, 0));

    CHECK_EQ(ckc_set_rate(CKC_HSI, 48000000, 0), -ENOENT);
    CHECK_EQ(ckc_set_enable(CKC_AUDIOCLK, true), -ENOENT);
    CHECK_OK(ckc_set_rate(CKC_AUDIOCLK, 12288000, 0));
    CHECK_RATE(CKC_AUDIOCLK, 12288000);
    CHECK_OK(ckc_set_rate(CKC_AUDIOCLK, 0, 0));
}

/* Without write access to the backup domain nothing seems to work that does not. */
static void test_backup_protection(void)
{
    ckc_sim_reset();
    CHECK_OK(ckc_set_enable(CKC_LSI, true));

    ckc_sim_protect_backup(true);
    CHECK_EQ(ckc_set_enable(CKC_LSE, true), -EIO);
    CHECK_EQ(ckc_set_enable(CKC_LSI, false), -EIO);
    CHECK_EQ(ckc_set_rate(CKC_MSI, 16000000, 0), -EIO);
    CHECK_EQ(ckc_set_parent(CKC_RTC_SEL, CKC_LSI), -EIO);
    CHECK_EQ(is_enabled(CKC_LSI), true);
    CHECK_OK(ckc_set_enable(CKC_MSI, true));
    CHECK_RATE(CKC_MSI, 4000000);
    ckc_sim_protect_backup(false);
}

static void check_pll_config(enum ckc_node_id pll, int refdiv, int fbdiv, int64_t frac, int postdiv)
{
    union ckc_pll_config cfg;

    CHECK_OK(ckc_pll_get_config(pll, &cfg));
    CHECK_EQ(cfg.fracpll.refdiv, refdiv);
    CHECK_EQ(cfg.fracpll.fbdiv, fbdiv);
    CHECK_EQ(cfg.fracpll.frac, frac);
    CHECK_EQ(cfg.fracpll.postdiv1 * cfg.fracpll.postdiv2, postdiv);
}

static void test_pll_rates(void)
{
    start_hse();

    /* whole ratios first, with the smallest reference divider and the slowest VCO */
    start_hse_pll(CKC_PLL4_REF, CKC_PLL4, 1200000000);
    check_pll_config(CKC_PLL4, 1, 30, 0, 1);
    start_hse_pll(CKC_PLL5_REF, CKC_PLL5, 532000000);
    check_pll_config(CKC_PLL5, 2, 133, 0, 5);
    start_hse_pll(CKC_PLL6_REF, CKC_PLL6, 500000000);
    check_pll_config(CKC_PLL6, 1, 25, 0, 2);
    start_hse_pll(CKC_PLL2_REF, CKC_PLL2, 600000000);
    start_hse_pll(CKC_PLL3_REF, CKC_PLL3, 800000000);
    start_hse_pll(CKC_PLL1_REF, CKC_PLL1, 1200000000);
    check_pll_config(CKC_PLL1, 1, 30, 0, 1);

    /* a fraction only when there is no whole ratio */
    CHECK_OK(ckc_set_parent(CKC_PLL7_REF, CKC_HSE));
    CHECK_OK(ckc_set_rate(CKC_PLL7, 196608000, 0));
    CHECK_OK(ckc_set_enable(CKC_PLL7, true));
    CHECK_RATE(CKC_PLL7, 196608000);
    CHECK_EQ(read_rcc(RCC_PLL_CFGR1(7)) & RCC_PLLCFGR1_SSMODRST, 0);
    CHECK_EQ(read_rcc(RCC_PLL_CFGR1(7) + RCC_PLLCFGR4), RCC_PLLCFGR4_DSMEN |
                                                            RCC_PLLCFGR4_FOUTPOSTDIVEN);

    /* the limits */
    start_pll(CKC_PLL8, 3200000000);
    CHECK_OK(ckc_set_rate(CKC_PLL8, 16326531, 0));
    CHECK_RATE(CKC_PLL8, 16326531);
    CHECK_EQ(ckc_set_rate(CKC_PLL8, 3200000001, 0), -EOVERFLOW);
    CHECK_EQ(ckc_set_rate(CKC_PLL8, 16000000, 0), -EOVERFLOW);
    CHECK_EQ(ckc_set_rate(CKC_PLL8, 0, 0), -EPERM);
    CHECK_EQ(ckc_set_rate(CKC_PLL1, 1200000001, 0), -EOVERFLOW);
    CHECK_NO_FAULT();
}

/*
 * The rate is never too high and close to the request, with every oscillator. Below 1280 MHz / 49
 * the HSI is too fast for a fraction.
 */
static void test_pll_sweep(void)
{
    static const enum ckc_node_id refs[] = { CKC_HSI, CKC_HSE, CKC_MSI };
    int64_t actual;
    int64_t rate;
    uint32_t i;

    start_hse();
    CHECK_OK(ckc_set_enable(CKC_MSI, true));
    CHECK_OK(ckc_set_rate(CKC_MSI, 16000000, 0));

    for (i = 0; i < ARRAY_LEN(refs); i++) {
        CHECK_OK(ckc_set_enable(CKC_PLL4, false));
        CHECK_OK(ckc_set_parent(CKC_PLL4_REF, refs[i]));
        CHECK_OK(ckc_set_rate(CKC_PLL4, 800000000, 0));
        CHECK_OK(ckc_set_enable(CKC_PLL4, true));
        for (rate = 27000000; rate <= 3200000000; rate += 77777777) {
            CHECK_OK(ckc_set_rate(CKC_PLL4, rate, 0));
            CHECK_RATE(CKC_PLL4, rate);
        }

        /* PLL1 has whole ratios only */
        CHECK_OK(ckc_set_enable(CKC_PLL1, false));
        CHECK_OK(ckc_set_parent(CKC_PLL1_REF, refs[i]));
        for (rate = 17000000; rate <= 1200000000; rate += 33333333) {
            CHECK_OK(ckc_set_rate(CKC_PLL1, rate, 0));
            CHECK_OK(ckc_set_enable(CKC_PLL1, true));
            actual = get_rate(CKC_PLL1);
            CHECK_EQ(actual <= rate && actual > rate - rate / 100, true);
        }
    }
}

/* The lowest rate that the driver tells can be set. */
static void test_pll_min_rate(void)
{
    static const enum ckc_node_id plls[] = { CKC_PLL1, CKC_PLL4, CKC_PLL8 };
    int64_t rate;
    uint32_t i;

    for (i = 0; i < ARRAY_LEN(plls); i++) {
        CHECK_EQ(ckc_pll_get_min_rate(plls[i], &rate), 0);
        CHECK_OK(ckc_set_rate(plls[i], rate, 0));
        CHECK_EQ(ckc_set_rate(plls[i], rate - 1, 0) != 0, true);
    }
}

static void test_pll_ref(void)
{
    ckc_sim_reset();

    /* the 4 MHz of the MSI are too slow, and an oscillator that is off is no source */
    CHECK_EQ(ckc_set_parent(CKC_PLL4_REF, CKC_HSE), -ENODEV);
    CHECK_OK(ckc_set_enable(CKC_MSI, true));
    CHECK_OK(ckc_set_parent(CKC_PLL4_REF, CKC_MSI));
    CHECK_EQ(ckc_set_rate(CKC_PLL4, 1000000000, 0), -EDOM);
    CHECK_OK(ckc_set_enable(CKC_MSI, false));
    CHECK_EQ(ckc_set_rate(CKC_PLL4, 1000000000, 0), -ENODATA);
    CHECK_OK(ckc_set_parent(CKC_PLL4_REF, CKC_HSI));

    /* a PLL that was never set does not start */
    CHECK_EQ(ckc_set_enable(CKC_PLL4, true), -EDOM);
    CHECK_EQ(ckc_set_enable(CKC_PLL1, true), -EDOM);
    CHECK_EQ(is_enabled(CKC_PLL4), false);
    CHECK_NO_FAULT();
}

static void test_pll_config(void)
{
    union ckc_pll_config good = { .fracpll = { .fbdiv = 30, .refdiv = 1, .postdiv1 = 2,
                                               .postdiv2 = 1 } };
    union ckc_pll_config cfg = good;

    start_hse();
    CHECK_OK(ckc_set_parent(CKC_PLL4_REF, CKC_HSE));
    CHECK_OK(ckc_pll_set_config(CKC_PLL4, &cfg));
    CHECK_RATE(CKC_PLL4, 0);
    CHECK_OK(ckc_set_enable(CKC_PLL4, true));
    CHECK_RATE(CKC_PLL4, 600000000);

    cfg.fracpll.refdiv = 0;
    CHECK_EQ(ckc_pll_set_config(CKC_PLL4, &cfg), -EDOM);
    cfg = good;
    cfg.fracpll.postdiv2 = 8;
    CHECK_EQ(ckc_pll_set_config(CKC_PLL4, &cfg), -EDOM);
    cfg = good;
    cfg.fracpll.fbdiv = 15;
    CHECK_EQ(ckc_pll_set_config(CKC_PLL4, &cfg), -EDOM);
    cfg = good;
    cfg.fracpll.frac = 1LL << 24;
    CHECK_EQ(ckc_pll_set_config(CKC_PLL4, &cfg), -EDOM);
    cfg = good;
    cfg.fracpll.fbdiv = 19;
    CHECK_EQ(ckc_pll_set_config(CKC_PLL4, &cfg), -EOVERFLOW);
    cfg.fracpll.frac = 1;
    CHECK_EQ(ckc_pll_set_config(CKC_PLL4, &cfg), -EDOM);
    cfg = good;
    cfg.fracpll.fbdiv = 81;
    CHECK_EQ(ckc_pll_set_config(CKC_PLL4, &cfg), -EOVERFLOW);
    CHECK_RATE(CKC_PLL4, 600000000);
    CHECK_NO_FAULT();

    /* PLL1: no fraction, no spread spectrum */
    cfg = good;
    cfg.fracpll.frac = 1;
    CHECK_EQ(ckc_pll_set_config(CKC_PLL1, &cfg), -EOPNOTSUPP);
    CHECK_EQ(ckc_pll_set_sscg(CKC_PLL1, 1000, 0), -EOPNOTSUPP);

    /* a new fraction reaches the running PLL without a stop, which the model would see */
    cfg = good;
    cfg.fracpll.frac = 1 << 23;
    CHECK_OK(ckc_pll_set_config(CKC_PLL4, &cfg));
    CHECK_RATE(CKC_PLL4, 610000000);
    CHECK_OK(ckc_set_parent(CKC_KER_USART1, CKC_PLL4));
    cfg.fracpll.frac = 1 << 22;
    CHECK_OK(ckc_pll_set_config(CKC_PLL4, &cfg));
    CHECK_RATE(CKC_PLL4, 605000000);

    /* any other change stops it: the caller has to move the channel first */
    CHECK_EQ(ckc_pll_set_config(CKC_PLL4, &good), 0);
    CHECK_EQ(ckc_sim_take_fault() != NULL, true);
}

static void test_spread(void)
{
    union ckc_pll_config cfg;

    start_hse();
    start_hse_pll(CKC_PLL4_REF, CKC_PLL4, 1200000000);

    /* 40 MHz / (128 * 10) = 31.25 kHz */
    CHECK_OK(ckc_pll_set_sscg(CKC_PLL4, 1800, 0));
    CHECK_OK(ckc_pll_get_config(CKC_PLL4, &cfg));
    CHECK_EQ(cfg.fracpll.spread_en, 1);
    CHECK_EQ(cfg.fracpll.down_spread, 1);
    CHECK_EQ(cfg.fracpll.spread, 18);
    CHECK_EQ(cfg.fracpll.spread_div, 10);
    CHECK_EQ(is_enabled(CKC_PLL4), true);
    CHECK_RATE(CKC_PLL4, 1200000000);
    CHECK_EQ(read_rcc(RCC_PLL_CFGR1(4)) & RCC_PLLCFGR1_SSMODRST, 0);

    CHECK_OK(ckc_pll_set_sscg(CKC_PLL4, 500, 1));
    CHECK_OK(ckc_pll_get_config(CKC_PLL4, &cfg));
    CHECK_EQ(cfg.fracpll.down_spread, 0);
    CHECK_EQ(ckc_pll_set_sscg(CKC_PLL4, 99, 0), -EPROTO);
    CHECK_EQ(ckc_pll_set_sscg(CKC_PLL4, 3200, 0), -EPROTO);
    CHECK_EQ(ckc_pll_set_sscg(CKC_PLL4, 1000, 2), -EPROTO);

    /* faster than the PLL can follow */
    cfg.fracpll.spread_div = 1;
    CHECK_EQ(ckc_pll_set_config(CKC_PLL4, &cfg), -EPROTO);

    CHECK_OK(ckc_pll_set_sscg(CKC_PLL4, 0, 0));
    CHECK_OK(ckc_pll_get_config(CKC_PLL4, &cfg));
    CHECK_EQ(cfg.fracpll.spread_en, 0);
    CHECK_EQ(read_rcc(RCC_PLL_CFGR1(4) + RCC_PLLCFGR4), RCC_PLLCFGR4_FOUTPOSTDIVEN);

    /* a new rate ends it, and it does not go with a fraction or a VCO at its limit */
    CHECK_OK(ckc_pll_set_sscg(CKC_PLL4, 1000, 0));
    CHECK_OK(ckc_set_rate(CKC_PLL4, 196608000, 0));
    CHECK_OK(ckc_pll_get_config(CKC_PLL4, &cfg));
    CHECK_EQ(cfg.fracpll.spread_en, 0);
    CHECK_EQ(ckc_pll_set_sscg(CKC_PLL4, 1000, 0), -EPROTO);
    CHECK_OK(ckc_set_rate(CKC_PLL4, 3200000000, 0));
    CHECK_EQ(ckc_pll_set_sscg(CKC_PLL4, 1000, 1), -EPROTO);
    CHECK_OK(ckc_pll_set_sscg(CKC_PLL4, 1000, 0));
}

static void test_channels(void)
{
    enum ckc_node_id parent;
    uint32_t flags;

    start_hse();
    start_hse_pll(CKC_PLL4_REF, CKC_PLL4, 1200000000);
    start_hse_pll(CKC_PLL5_REF, CKC_PLL5, 532000000);

    /* best source without a flag */
    CHECK_OK(ckc_set_rate(CKC_KER_OSPI1, 133000000, 0));
    CHECK_EQ(get_mux(CKC_KER_OSPI1), SEL_PLL5);
    CHECK_EQ(get_div(CKC_KER_OSPI1), 4);
    CHECK_RATE(CKC_KER_OSPI1, 133000000);
    CHECK_EQ(read_rcc(0x1018 + 4 * 48), 0x41);
    CHECK_EQ(read_rcc(0x1118 + 4 * 48), 0);
    CHECK_EQ(read_rcc(0x1224 + 4 * 48), 0x43);

    /* given source; above the limit of the channel the limit counts */
    CHECK_OK(ckc_parent_to_rate_flags(CKC_KER_SDMMC1, CKC_PLL4, &flags));
    CHECK_OK(ckc_set_rate(CKC_KER_SDMMC1, 500000000, flags));
    CHECK_RATE(CKC_KER_SDMMC1, 200000000);
    CHECK_OK(ckc_set_rate(CKC_KER_SDMMC1, 199999999, flags));
    CHECK_RATE(CKC_KER_SDMMC1, 171428571);

    /* both dividers: 1200 MHz / 400 kHz = 3000 needs 1024 * 3 */
    CHECK_OK(ckc_set_rate(CKC_KER_SDMMC1, 400000, flags));
    CHECK_EQ(get_div(CKC_KER_SDMMC1), 3072);
    CHECK_EQ(read_rcc(0x1118 + 4 * 51), 0x3FF);
    CHECK_OK(ckc_set_rate(CKC_KER_SDMMC1, 10000000, flags));
    CHECK_EQ(get_div(CKC_KER_SDMMC1), 120);
    CHECK_EQ(read_rcc(0x1118 + 4 * 51), 1);
    CHECK_OK(ckc_set_rate(CKC_KER_SDMMC1, 200000000, flags));
    CHECK_EQ(ckc_set_rate(CKC_KER_SDMMC1, 18000, flags), -EPERM);

    /* divisors that the hardware has */
    CHECK_OK(ckc_div_set_value(CKC_KER_SDMMC1, 255));
    CHECK_EQ(ckc_div_set_value(CKC_KER_SDMMC1, 256), -ERANGE);
    CHECK_EQ(ckc_div_set_value(CKC_KER_SDMMC1, 64), -ERANGE);
    CHECK_OK(ckc_div_set_value(CKC_KER_SDMMC1, 65535));
    CHECK_EQ(ckc_div_set_value(CKC_KER_SDMMC1, 65536), -ERANGE);
    CHECK_EQ(ckc_div_set_value(CKC_KER_SDMMC1, 4), -EPERM);

    /* a new source keeps the rate */
    CHECK_OK(ckc_set_rate(CKC_KER_USART2_UART4, 40000000, CKC_RATE_F_SRC_CLK(SEL_PLL4)));
    CHECK_OK(ckc_set_parent(CKC_KER_USART2_UART4, CKC_HSE));
    CHECK_RATE(CKC_KER_USART2_UART4, 40000000);
    CHECK_OK(ckc_set_parent(CKC_KER_USART2_UART4, CKC_PLL5));
    CHECK_RATE(CKC_KER_USART2_UART4, 38000000);

    /* sources the channel does not have, or that do not run */
    CHECK_EQ(ckc_set_parent(CKC_KER_USART2_UART4, CKC_LSE), -ENODEV);
    CHECK_EQ(ckc_mux_set_value(CKC_KER_USART2_UART4, SEL_LSE), -ERANGE);
    CHECK_EQ(ckc_mux_set_value(CKC_KER_LTDC, SEL_HSE), -ERANGE);
    CHECK_EQ(ckc_mux_set_value(CKC_KER_LPTIM1_LPTIM2, SEL_LSE), -ENODEV);
    CHECK_EQ(get_mux(CKC_KER_LPTIM1_LPTIM2), SEL_HSI);
    CHECK_EQ(ckc_set_parent(CKC_KER_LPTIM1_LPTIM2, CKC_LSE), -ENODEV);
    CHECK_EQ(ckc_set_parent(CKC_KER_LPTIM1_LPTIM2, CKC_PLL6), -ENODEV);
    CHECK_OK(ckc_set_enable(CKC_LSE, true));
    CHECK_OK(ckc_set_parent(CKC_KER_LPTIM1_LPTIM2, CKC_LSE));
    CHECK_RATE(CKC_KER_LPTIM1_LPTIM2, 32768);
    CHECK_OK(ckc_get_parent(CKC_KER_LPTIM1_LPTIM2, &parent));
    CHECK_EQ(parent, CKC_LSE);
    CHECK_NO_FAULT();

    /* a switch keeps the setting */
    CHECK_OK(ckc_set_enable(CKC_KER_OSPI1, false));
    CHECK_EQ(is_enabled(CKC_KER_OSPI1), false);
    CHECK_RATE(CKC_KER_OSPI1, 133000000);
    CHECK_RATE(CKC_PERIPH_OSPI1, 0);
    CHECK_EQ(read_rcc(0x1018 + 4 * 48), 0x41);
    CHECK_OK(ckc_set_enable(CKC_KER_OSPI1, true));
    CHECK_RATE(CKC_PERIPH_OSPI1, 133000000);
    CHECK_EQ(ckc_set_enable(CKC_ICN_HS_MCU, false), -EOPNOTSUPP);
}

/* The source may have become too fast while the channel was off. */
static void test_enable_limit(void)
{
    start_hse();
    start_hse_pll(CKC_PLL4_REF, CKC_PLL4, 200000000);
    CHECK_OK(ckc_set_enable(CKC_KER_SDMMC1, false));
    CHECK_OK(ckc_set_rate(CKC_KER_SDMMC1, 200000000, CKC_RATE_F_SRC_CLK(SEL_PLL4)));
    CHECK_OK(ckc_set_rate(CKC_PLL4, 400000000, 0));
    CHECK_EQ(ckc_set_enable(CKC_KER_SDMMC1, true), -EPERM);
    CHECK_EQ(is_enabled(CKC_KER_SDMMC1), false);
    CHECK_OK(ckc_set_rate(CKC_KER_SDMMC1, 200000000, CKC_RATE_F_SRC_CLK(SEL_PLL4)));
    CHECK_OK(ckc_set_enable(CKC_KER_SDMMC1, true));
    CHECK_RATE(CKC_KER_SDMMC1, 200000000);
}

/* The first divider holds 3, which it cannot divide by; it is written although 1 is the goal. */
static void test_reserved_divider(void)
{
    uint32_t div;

    ckc_sim_reset();
    CHECK_EQ(ckc_mmio_write32(ckc_mmio_get_base(RCC__SFR) + 0x1118 + 4 * 51, 2, 0), 0);
    ckc_sim_take_fault();
    CHECK_RATE(CKC_KER_SDMMC1, 0);
    CHECK_EQ(ckc_div_get_value(CKC_KER_SDMMC1, &div), -ENODATA);
    CHECK_OK(ckc_set_rate(CKC_KER_SDMMC1, HSI_RATE, CKC_RATE_F_SRC_CLK(SEL_HSI)));
    CHECK_RATE(CKC_KER_SDMMC1, HSI_RATE);
    CHECK_EQ(read_rcc(0x1118 + 4 * 51), 0);
}

/* The model checks the limits at every write, so this shows that no step is too fast. */
static void test_channel_transitions(void)
{
    static const uint32_t divs[] = { 6, 7, 9, 64, 66, 128, 132, 256, 1024, 3072, 65536 };
    static const uint32_t sels[] = { SEL_PLL4, SEL_PLL5, SEL_HSI, SEL_HSE };
    uint32_t from;
    uint32_t to;
    uint32_t i;

    start_hse();
    start_hse_pll(CKC_PLL4_REF, CKC_PLL4, 1200000000);
    start_hse_pll(CKC_PLL5_REF, CKC_PLL5, 532000000);

    for (from = 0; from < ARRAY_LEN(divs); from++) {
        for (to = 0; to < ARRAY_LEN(divs); to++) {
            for (i = 0; i < ARRAY_LEN(sels); i++) {
                CHECK_OK(ckc_mux_set_value(CKC_KER_ETH1PTP_ETH2PTP, sels[i]));
                CHECK_OK(ckc_div_set_value(CKC_KER_ETH1PTP_ETH2PTP, divs[from] - 1));
                CHECK_OK(ckc_div_set_value(CKC_KER_ETH1PTP_ETH2PTP, divs[to] - 1));
                CHECK_EQ(get_div(CKC_KER_ETH1PTP_ETH2PTP), divs[to]);
                CHECK_EQ(get_mux(CKC_KER_ETH1PTP_ETH2PTP), sels[i]);
            }
        }
    }
    CHECK_OK(ckc_set_rate(CKC_KER_ETH1PTP_ETH2PTP, 200000000, CKC_RATE_F_SRC_CLK(SEL_PLL4)));
    CHECK_OK(ckc_set_rate(CKC_KER_ETH1PTP_ETH2PTP, 40000000, CKC_RATE_F_SRC_CLK(SEL_HSE)));
    CHECK_OK(ckc_set_rate(CKC_KER_ETH1PTP_ETH2PTP, 200000000, CKC_RATE_F_SRC_CLK(SEL_PLL4)));
}

static void test_buses(void)
{
    start_hse();
    start_hse_pll(CKC_PLL4_REF, CKC_PLL4, 1200000000);

    /* the slow bus clock stays within its limit by itself */
    CHECK_OK(ckc_set_rate(CKC_ICN_HS_MCU, 400000000, 0));
    CHECK_RATE(CKC_ICN_HS_MCU, 400000000);
    CHECK_RATE(CKC_ICN_LS_MCU, 200000000);
    CHECK_EQ(ckc_div_set_value(CKC_ICN_LS_MCU, 0), -EPERM);
    CHECK_OK(ckc_set_rate(CKC_ICN_HS_MCU, 200000000, 0));
    CHECK_RATE(CKC_ICN_LS_MCU, 100000000);
    CHECK_OK(ckc_set_rate(CKC_ICN_LS_MCU, 200000000, 0));
    CHECK_RATE(CKC_ICN_LS_MCU, 200000000);

    CHECK_OK(ckc_set_rate(CKC_ICN_APB1, 60000000, 0));
    CHECK_RATE(CKC_ICN_APB1, 50000000);
    CHECK_EQ(get_div(CKC_ICN_APB1), 4);
    CHECK_EQ(ckc_div_set_value(CKC_ICN_APB1, 2), -ERANGE);
    CHECK_EQ(ckc_div_set_value(CKC_ICN_APB1, 31), -ERANGE);
    CHECK_EQ(ckc_set_rate(CKC_ICN_APB1, 12000000, 0), -EPERM);

    /* timers: twice or four times the bus, not above the clock before the divider */
    CHECK_RATE(CKC_KER_TIMG1, 100000000);
    CHECK_OK(ckc_set_rate(CKC_KER_TIMG1, 200000000, 0));
    CHECK_RATE(CKC_KER_TIMG1, 200000000);
    CHECK_EQ(read_rcc(RCC_TIMG1PRER), RCC_DIVR_RDY | 1);
    CHECK_OK(ckc_div_set_value(CKC_ICN_APB1, 15));
    CHECK_RATE(CKC_KER_TIMG1, 50000000);
    CHECK_OK(ckc_set_rate(CKC_KER_TIMG1, 25000000, 0));
    CHECK_RATE(CKC_KER_TIMG1, 25000000);
    CHECK_EQ(ckc_set_rate(CKC_KER_TIMG1, 12500000, 0), -EPERM);
    CHECK_EQ(ckc_div_set_value(CKC_KER_TIMG1, 0), -ERANGE);
    CHECK_RATE(CKC_KER_TIMG2, 200000000);
    CHECK_OK(ckc_div_set_value(CKC_ICN_APB1, 1));
    CHECK_RATE(CKC_KER_TIMG1, 200000000);
    CHECK_RATE(CKC_PERIPH_TIM2, 200000000);
    CHECK_RATE(CKC_PERIPH_TIM1, 200000000);
}

static void test_cpu1(void)
{
    enum ckc_node_id parent;

    start_hse();
    CHECK_EQ(ckc_set_parent(CKC_CPU1, CKC_PLL1), -ENODEV);
    start_hse_pll(CKC_PLL1_REF, CKC_PLL1, 1200000000);
    CHECK_EQ(read_ssc(SSC_PLL_EN),
             SSC_PLL_EN_PLL_EN | SSC_PLL_EN_LOCKP | SSC_PLL_EN_NRESET_SWPLL);

    CHECK_OK(ckc_set_rate(CKC_CPU1, 1200000000, 0));
    CHECK_RATE(CKC_CPU1, 1200000000);
    CHECK_OK(ckc_get_parent(CKC_CPU1, &parent));
    CHECK_EQ(parent, CKC_PLL1);

    /* another rate goes over the clock of the RCC */
    CHECK_OK(ckc_set_parent(CKC_CPU1, CKC_CPU1_EXT));
    CHECK_RATE(CKC_CPU1, HSI_RATE);
    CHECK_OK(ckc_div_set_value(CKC_CPU1_EXT, 1));
    CHECK_RATE(CKC_CPU1, HSI_RATE / 2);
    CHECK_OK(ckc_set_rate(CKC_PLL1, 800000000, 0));
    CHECK_OK(ckc_set_parent(CKC_CPU1, CKC_PLL1));
    CHECK_RATE(CKC_CPU1, 800000000);
    CHECK_OK(ckc_set_parent(CKC_CPU1, CKC_CPU1_EXT));
    CHECK_OK(ckc_set_enable(CKC_PLL1, false));
    CHECK_EQ(read_ssc(SSC_PLL_EN), 0);
    CHECK_RATE(CKC_PLL1, 0);

    /* the model sees a PLL that stops below the CPU */
    CHECK_OK(ckc_set_enable(CKC_PLL1, true));
    CHECK_OK(ckc_set_parent(CKC_CPU1, CKC_PLL1));
    CHECK_EQ(ckc_set_enable(CKC_PLL1, false), 0);
    CHECK_EQ(ckc_sim_take_fault() != NULL, true);
}

static void test_rtc(void)
{
    enum ckc_node_id parent;

    start_hse();
    CHECK_EQ(ckc_get_parent(CKC_RTC_SEL, &parent), -ENODEV);
    CHECK_EQ(ckc_set_parent(CKC_RTC_SEL, CKC_HSE_RTC), 0);
    CHECK_EQ(ckc_sim_take_fault() != NULL, true); /* the divider has to come first */

    start_hse();
    CHECK_OK(ckc_set_rate(CKC_HSE_RTC, 4000000, 0));
    CHECK_EQ(get_div(CKC_HSE_RTC), 11);
    CHECK_OK(ckc_set_rate(CKC_HSE_RTC, 1000000, 0));
    CHECK_OK(ckc_set_parent(CKC_RTC_SEL, CKC_HSE_RTC));
    CHECK_OK(ckc_set_enable(CKC_RTC_SEL, true));
    CHECK_OK(ckc_set_enable(CKC_PERIPH_RTC, true));
    CHECK_RATE(CKC_PERIPH_RTC, 1000000);

    /* one choice per life of the backup domain */
    CHECK_OK(ckc_set_enable(CKC_LSE, true));
    CHECK_OK(ckc_set_parent(CKC_RTC_SEL, CKC_HSE_RTC));
    CHECK_EQ(ckc_set_parent(CKC_RTC_SEL, CKC_LSE), -EOPNOTSUPP);
    CHECK_OK(ckc_set_enable(CKC_RTC_SEL, false));
    CHECK_RATE(CKC_PERIPH_RTC, 0);
}

static void test_selects(void)
{
    start_hse();

    CHECK_OK(ckc_set_parent(CKC_USB2PHY1_SEL, CKC_HSE_KER));
    CHECK_EQ(read_rcc(0x800), 0x8004);
    CHECK_RATE(CKC_PERIPH_USB2PHY1, HSE_RATE);
    CHECK_OK(ckc_set_enable(CKC_PERIPH_USB2PHY1, true));
    CHECK_EQ(read_rcc(0x800), 0x8006);
    CHECK_OK(ckc_set_parent(CKC_USB2PHY1_SEL, CKC_KER_USB2PHY1));
    CHECK_EQ(read_rcc(0x800), 0x6);

    CHECK_OK(ckc_set_parent(CKC_ADC3_SEL, CKC_KER_ADC12));
    CHECK_EQ(get_mux(CKC_ADC3_SEL), 2);
    CHECK_EQ(read_rcc(0x7EC), 0x2004);
    CHECK_EQ(ckc_set_parent(CKC_DTS_SEL, CKC_MSI_KER), -ENODEV);
    CHECK_OK(ckc_set_parent(CKC_DTS_SEL, CKC_HSE_KER));
    CHECK_RATE(CKC_PERIPH_DTS, HSE_RATE);

    CHECK_OK(ckc_set_enable(CKC_LSI, true));
    CHECK_OK(ckc_set_enable(CKC_LSE, true));
    CHECK_RATE(CKC_CPU3_SYSTICK, 32000);
    CHECK_OK(ckc_set_parent(CKC_CPU3_SYSTICK, CKC_LSE));
    CHECK_RATE(CKC_CPU3_SYSTICK, 32768);
    CHECK_OK(ckc_set_parent(CKC_D3PER, CKC_LSI));
    CHECK_RATE(CKC_D3PER, 32000);

    CHECK_OK(ckc_set_rate(CKC_KER_MCO1, 1000000, 0));
    CHECK_EQ(is_enabled(CKC_MCO1), false);
    CHECK_OK(ckc_set_enable(CKC_MCO1, true));
    CHECK_EQ(is_enabled(CKC_MCO1), true);
    CHECK_RATE(CKC_MCO1, 1000000);
    CHECK_EQ(read_rcc(0x494), 0x100);
    CHECK_EQ(ckc_div_set_value(CKC_MCO1, 0), -ENOENT);
    CHECK_EQ(ckc_set_enable(CKC_DTS_SEL, true), -ENOENT);
}

/* A switch changes its own bit and nothing else. */
static void test_gates(void)
{
    static const struct {
        enum ckc_node_id id;
        uint32_t offset;
        uint32_t off;
        uint32_t on;
    } gates[] = {
        { CKC_PERIPH_USART2, 0x780, 0x4, 0x6 },
        { CKC_PERIPH_GPIOA, 0x52C, 0x4, 0x6 },
        { CKC_PERIPH_GPIOK, 0x554, 0x4, 0x6 },
        { CKC_PERIPH_ETH1_MAC, 0x7F0, 0xA44, 0xA46 },
        { CKC_PERIPH_ETH1, 0x7F0, 0xA44, 0xA64 },
        { CKC_PERIPH_ETH2_TX, 0x7F4, 0xA44, 0xB44 },
        { CKC_PERIPH_ETH2_RX, 0x7F4, 0xA44, 0xE44 },
        { CKC_PERIPH_ETHSW_REF, 0x818, 0x400044, 0x600044 },
        { CKC_PERIPH_TRACE, 0x520, 0, 0x200 },
        { CKC_PERIPH_DDRCP, 0x4D4, 0x5, 0x7 },
    };
    uint32_t i;

    ckc_sim_reset();
    for (i = 0; i < ARRAY_LEN(gates); i++) {
        CHECK_EQ(read_rcc(gates[i].offset), gates[i].off);
        CHECK_OK(ckc_gate_set_enable(gates[i].id, true));
        CHECK_EQ(read_rcc(gates[i].offset), gates[i].on);
        CHECK_EQ(is_enabled(gates[i].id), true);
        CHECK_OK(ckc_set_enable(gates[i].id, false));
        CHECK_EQ(read_rcc(gates[i].offset), gates[i].off);
    }
    CHECK_EQ(ckc_gate_set_enable(CKC_KER_FMC, true), -ENOENT);
    CHECK_EQ(ckc_set_rate(CKC_PERIPH_USART2, 1000000, 0), -ENOENT);
}

/* determine_rate() tells what set_rate() does and writes nothing. */
static void test_determine_rate(void)
{
    static const enum ckc_node_id nodes[] = {
        CKC_PLL4, CKC_PLL1, CKC_ICN_HS_MCU, CKC_KER_SDMMC1, CKC_ICN_LS_MCU, CKC_ICN_APB2, CKC_CPU1,
    };
    struct ckc_rate_request request;
    enum ckc_node_id parent;
    int64_t before;
    uint32_t i;

    start_hse();
    start_hse_pll(CKC_PLL5_REF, CKC_PLL5, 532000000);

    for (i = 0; i < ARRAY_LEN(nodes); i++) {
        before = get_rate(nodes[i]);
        request.rate = 50000000;
        CHECK_OK(ckc_determine_rate(nodes[i], &request, 0));
        CHECK_EQ(get_rate(nodes[i]), before);
        CHECK_EQ(ckc_set_rate(nodes[i], 50000000, 0), 0);
        CHECK_EQ(ckc_set_enable(nodes[i], true) != -EBUSY, true);
        CHECK_NO_FAULT();
        CHECK_EQ(get_rate(nodes[i]), request.rate);
        CHECK_OK(ckc_get_parent(nodes[i], &parent));
        CHECK_EQ(parent, request.best_parent_id);
        CHECK_EQ(get_rate(parent), request.best_parent_rate);
    }
}

int main(void)
{
    ckc_init();

    test_power_on();
    test_oscillators();
    test_backup_protection();
    test_pll_rates();
    test_pll_sweep();
    test_pll_min_rate();
    test_pll_ref();
    test_pll_config();
    test_spread();
    test_channels();
    test_enable_limit();
    test_reserved_divider();
    test_channel_transitions();
    test_buses();
    test_cpu1();
    test_rtc();
    test_selects();
    test_gates();
    test_determine_rate();

    return test_result();
}
