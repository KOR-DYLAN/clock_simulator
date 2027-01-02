// SPDX-License-Identifier: BSD-3-Clause
/* SAMA7G5 clock driver tests against the register model, which checks the rules of the PMC. */

#define TEST_RATE_STEP 12 /* 50 MHz / 2^22 */

#include "test_sim.h"

#define RC_RATE   12000000
#define XTAL_RATE 24000000
#define SLOW_RATE 32000

/* Source select values */
#define SEL_FCLK_SLOW   0U
#define SEL_FCLK_MAINCK 1U
#define SEL_FCLK_CPUPLL 2U
#define SEL_FCLK_SYSPLL 3U
#define SEL_MCK0        3U
#define SEL_MAINCK      2U
#define SEL_SYSPLL      5U

#define ARRAY_LEN(array) ((uint32_t)(sizeof(array) / sizeof((array)[0])))

static void start_xtal(void)
{
    CHECK_OK(ckc_set_enable(CKC_MAIN_XTAL, true));
    CHECK_OK(ckc_set_parent(CKC_MAINCK, CKC_MAIN_XTAL));
    CHECK_RATE(CKC_MAINCK, XTAL_RATE);
}

static void test_power_on(void)
{
    ckc_sim_reset();

    CHECK_RATE(CKC_MAINCK, RC_RATE);
    CHECK_RATE(CKC_TD_SLCK, SLOW_RATE);
    CHECK_RATE(CKC_FCLK, RC_RATE);
    CHECK_RATE(CKC_CPU_CLK, RC_RATE);
    CHECK_RATE(CKC_MCK0, RC_RATE);
    CHECK_RATE(CKC_SYSPLL, 0);
    CHECK_EQ(is_enabled(CKC_SYSPLL), false);
    CHECK_EQ(is_enabled(CKC_MAIN_XTAL), false);
    CHECK_EQ(is_enabled(CKC_PERIPH_UHPHS), false);
    CHECK_NO_FAULT();
}

static void test_oscillators(void)
{
    struct ckc_rate_request request = { .rate = 11000000 };

    ckc_sim_reset();

    /* the crystal has to run before it is taken, and the source in use must stay on */
    CHECK_EQ(ckc_set_parent(CKC_MAINCK, CKC_MAIN_XTAL), -ENODEV);
    start_xtal();
    CHECK_OK(ckc_set_enable(CKC_MAIN_RC, false));
    CHECK_EQ(ckc_set_parent(CKC_MAINCK, CKC_MAIN_RC), -ENODEV);
    CHECK_OK(ckc_set_enable(CKC_MAIN_RC, true));
    CHECK_OK(ckc_set_parent(CKC_MAINCK, CKC_MAIN_RC));
    CHECK_OK(ckc_set_enable(CKC_MAIN_XTAL, false));
    CHECK_RATE(CKC_MAINCK, RC_RATE);

    CHECK_OK(ckc_set_parent(CKC_TD_SLCK, CKC_XTAL32K));
    CHECK_RATE(CKC_TD_SLCK, 32768);

    CHECK_EQ(ckc_set_rate(CKC_MAIN_XTAL, 11000000, 0), -ERANGE);
    CHECK_EQ(ckc_set_rate(CKC_MAIN_XTAL, 51000000, 0), -ERANGE);
    CHECK_EQ(ckc_determine_rate(CKC_MAIN_XTAL, &request, 0), -ERANGE);
    request.rate = XTAL_RATE;
    CHECK_OK(ckc_determine_rate(CKC_MAIN_XTAL, &request, 0));
    CHECK_EQ(request.best_parent_id, CKC_INVALID_NODE_ID);
    CHECK_EQ(ckc_set_enable(CKC_SLOW_RC, false), -ENOENT);
}

static void test_pll_rates(void)
{
    static const struct {
        enum ckc_node_id pll;
        int64_t rate;
        int64_t max_rate;
    } plls[] = {
        { CKC_CPUPLL, 800000000, 1000000000 },  { CKC_SYSPLL, 400000000, 416000000 },
        { CKC_DDRPLL, 533000000, 533000000 },   { CKC_IMGPLL, 266000000, 266000000 },
        { CKC_BAUDPLL, 200000000, 208000000 },  { CKC_AUDIOPLL, 196608000, 200000000 },
        { CKC_ETHPLL, 125000000, 125000000 },
    };
    int64_t rate;
    uint32_t i;

    ckc_sim_reset();
    CHECK_EQ(ckc_set_rate(CKC_AUDIOPLL, 100000000, 0), -ENODATA); /* no crystal */
    start_xtal();

    for (i = 0; i < ARRAY_LEN(plls); i++) {
        CHECK_EQ(ckc_set_enable(plls[i].pll, true), -ENODATA); /* never set */
        start_pll(plls[i].pll, plls[i].rate);
        CHECK_EQ(ckc_pll_get_max_rate(plls[i].pll, &rate), 0);
        CHECK_EQ(rate, plls[i].max_rate);
        CHECK_EQ(ckc_set_rate(plls[i].pll, plls[i].max_rate + 1, 0), -EOVERFLOW);
        CHECK_RATE(plls[i].pll, plls[i].rate);
        CHECK_NO_FAULT();
    }

    /* each PLL kept its own setting behind the shared registers */
    for (i = 0; i < ARRAY_LEN(plls); i++) {
        CHECK_RATE(plls[i].pll, plls[i].rate);
        CHECK_OK(ckc_set_enable(plls[i].pll, false));
        CHECK_RATE(plls[i].pll, 0);
        CHECK_OK(ckc_set_enable(plls[i].pll, true));
        CHECK_RATE(plls[i].pll, plls[i].rate);
    }
}

/* Over the whole range: the error stays small, whatever the reference */
static void test_pll_range(void)
{
    static const int64_t refs[] = { 12000000, 19200000, 24000000, 27000000, 32000000, 48000000 };
    int64_t rate;
    int64_t diff;
    uint32_t i;

    ckc_sim_reset();
    for (i = 0; i < ARRAY_LEN(refs); i++) {
        CHECK_EQ(ckc_set_rate(CKC_MAIN_XTAL, refs[i], 0), 0);
        CHECK_OK(ckc_set_enable(CKC_MAIN_XTAL, true));
        for (rate = 2400000; rate <= 125000000; rate += 1234567) {
            CHECK_OK(ckc_set_rate(CKC_ETHPLL, rate, 0));
            CHECK_OK(ckc_set_enable(CKC_ETHPLL, true));
            diff = get_rate(CKC_ETHPLL) - rate;
            CHECK_EQ(diff >= -12 && diff <= 0, true);
        }
        CHECK_OK(ckc_set_enable(CKC_ETHPLL, false));
        CHECK_OK(ckc_set_enable(CKC_MAIN_XTAL, false));
    }
    CHECK_EQ(ckc_set_rate(CKC_MAIN_XTAL, XTAL_RATE, 0), 0);
}

static void test_pll_config(void)
{
    union ckc_pll_config cfg;
    union ckc_pll_config back;

    ckc_sim_reset();
    start_xtal();
    start_pll(CKC_SYSPLL, 400000000);
    CHECK_EQ(ckc_pll_get_config(CKC_SYSPLL, &cfg), 0);

    /* 24 MHz * 33.5 / 2 */
    cfg.fracpll.mul = 33;
    cfg.fracpll.frac = 1 << 21;
    cfg.fracpll.div = 2;
    CHECK_OK(ckc_pll_set_config(CKC_SYSPLL, &cfg));
    CHECK_RATE(CKC_SYSPLL, 402000000);
    CHECK_EQ(ckc_pll_get_config(CKC_SYSPLL, &back), 0);
    CHECK_EQ(back.fracpll.mul, 33);
    CHECK_EQ(back.fracpll.frac, 1 << 21);
    CHECK_EQ(back.fracpll.div, 2);

    cfg.fracpll.div = 1; /* 804 MHz is too fast for the PMC */
    CHECK_EQ(ckc_pll_set_config(CKC_SYSPLL, &cfg), -EOVERFLOW);
    cfg.fracpll.mul = 24; /* core below 600 MHz */
    cfg.fracpll.div = 2;
    CHECK_EQ(ckc_pll_set_config(CKC_SYSPLL, &cfg), -EOVERFLOW);
    cfg.fracpll.mul = 0;
    CHECK_EQ(ckc_pll_set_config(CKC_SYSPLL, &cfg), -EDOM);
    CHECK_RATE(CKC_SYSPLL, 402000000);
    CHECK_NO_FAULT();
}

static void test_pll_spread(void)
{
    union ckc_pll_config cfg;
    int64_t depth;

    ckc_sim_reset();
    start_xtal();

    /* without a fraction, or on a PLL that is off, there is nothing to take the depth from */
    CHECK_OK(ckc_set_rate(CKC_SYSPLL, 402000000, 0));
    CHECK_EQ(ckc_pll_set_sscg(CKC_SYSPLL, 1000, 0), -EPROTO);
    start_pll(CKC_SYSPLL, 384000000);
    CHECK_EQ(ckc_pll_set_sscg(CKC_SYSPLL, 1000, 0), -EPROTO);

    start_pll(CKC_SYSPLL, 402000000);
    CHECK_OK(ckc_pll_set_sscg(CKC_SYSPLL, 1000, 0));
    CHECK_EQ(ckc_pll_get_config(CKC_SYSPLL, &cfg), 0);
    CHECK_EQ(cfg.fracpll.spread_en, 1);
    depth = 64LL * cfg.fracpll.spread_step * cfg.fracpll.spread_nstep;
    CHECK_EQ(depth > 0 && depth * 100 <= ((int64_t)cfg.fracpll.mul << 22) + cfg.fracpll.frac, true);
    CHECK_EQ(depth <= cfg.fracpll.frac, true);
    CHECK_OK(ckc_pll_set_config(CKC_SYSPLL, &cfg));

    /* a new rate, 0 and a stop each end the modulation in the right order */
    CHECK_OK(ckc_set_rate(CKC_SYSPLL, 390000000, 0));
    CHECK_EQ(ckc_pll_get_config(CKC_SYSPLL, &cfg), 0);
    CHECK_EQ(cfg.fracpll.spread_en, 0);
    CHECK_OK(ckc_pll_set_sscg(CKC_SYSPLL, 500, 0));
    CHECK_OK(ckc_pll_set_sscg(CKC_SYSPLL, 0, 0));
    CHECK_OK(ckc_pll_set_sscg(CKC_SYSPLL, 500, 0));
    CHECK_OK(ckc_set_enable(CKC_SYSPLL, false));
}

/* The pin of the audio PLL has a divider of its own and never exceeds 100 MHz. */
static void test_pll_io(void)
{
    union ckc_pll_config cfg;

    ckc_sim_reset();
    start_xtal();
    start_pll(CKC_AUDIOPLL, 196608000);

    CHECK_OK(ckc_set_rate(CKC_AUDIOPLL_IO, 49152000, 0));
    CHECK_OK(ckc_set_enable(CKC_AUDIOPLL_IO, true));
    CHECK_RATE(CKC_AUDIOPLL_IO, 49152000);
    CHECK_RATE(CKC_AUDIOPLL, 196608000);
    CHECK_OK(ckc_set_rate(CKC_AUDIOPLL_IO, 200000000, 0));
    CHECK_EQ(get_rate(CKC_AUDIOPLL_IO) <= 100000000, true);
    CHECK_OK(ckc_set_rate(CKC_AUDIOPLL, 200000000, 0));
    CHECK_EQ(get_rate(CKC_AUDIOPLL_IO) <= 100000000, true);

    /* twice the core rate behind the same divider of the pin */
    CHECK_EQ(ckc_pll_get_config(CKC_AUDIOPLL, &cfg), 0);
    cfg.fracpll.mul = 25;
    cfg.fracpll.frac = 0;
    cfg.fracpll.div = 6;
    CHECK_OK(ckc_pll_set_config(CKC_AUDIOPLL, &cfg));
    CHECK_OK(ckc_set_rate(CKC_AUDIOPLL_IO, 100000000, 0));
    CHECK_EQ(get_div(CKC_AUDIOPLL_IO), 6);
    cfg.fracpll.mul = 50;
    CHECK_OK(ckc_pll_set_config(CKC_AUDIOPLL, &cfg));
    CHECK_EQ(get_div(CKC_AUDIOPLL_IO), 12);

    CHECK_OK(ckc_set_enable(CKC_AUDIOPLL_IO, false));
    CHECK_EQ(is_enabled(CKC_AUDIOPLL_IO), false);
}

/* From every CPU setting to every other: neither FCLK nor MCK0 may exceed its limit on the way. */
/* The divider of the pin changes only while the spread spectrum stands, which goes on after that. */
static void test_pll_io_spread(void)
{
    union ckc_pll_config before;
    union ckc_pll_config after;

    start_pll(CKC_AUDIOPLL, 196608000);
    CHECK_OK(ckc_pll_set_sscg(CKC_AUDIOPLL, 500, 0));
    CHECK_EQ(ckc_pll_get_config(CKC_AUDIOPLL, &before), 0);
    CHECK_EQ(before.fracpll.spread_en, true);

    CHECK_OK(ckc_set_rate(CKC_AUDIOPLL_IO, 12288000, 0));
    CHECK_RATE(CKC_AUDIOPLL_IO, 12288000);
    CHECK_OK(ckc_set_enable(CKC_AUDIOPLL_IO, false));
    CHECK_OK(ckc_set_rate(CKC_AUDIOPLL_IO, 49152000, 0));

    CHECK_EQ(ckc_pll_get_config(CKC_AUDIOPLL, &after), 0);
    CHECK_EQ(after.fracpll.spread_en, true);
    CHECK_EQ(after.fracpll.spread_step, before.fracpll.spread_step);
    CHECK_EQ(after.fracpll.spread_nstep, before.fracpll.spread_nstep);
    CHECK_OK(ckc_pll_set_sscg(CKC_AUDIOPLL, 0, 0));
}

/* A PLL at its highest rate starts with every crystal. */
static void test_pll_max_rate(void)
{
    int64_t xtal;

    for (xtal = 12000000; xtal <= 50000000; xtal += 12345) {
        CHECK_OK(ckc_set_rate(CKC_AUDIOPLL, 196608000, 0));
        CHECK_OK(ckc_set_enable(CKC_AUDIOPLL, false));
        CHECK_OK(ckc_set_rate(CKC_MAIN_XTAL, xtal, 0));
        CHECK_OK(ckc_set_rate(CKC_AUDIOPLL, 200000000, 0));
        CHECK_OK(ckc_set_enable(CKC_AUDIOPLL, true));
        CHECK_EQ(get_rate(CKC_AUDIOPLL) <= 200000000, true);
    }
    CHECK_OK(ckc_set_rate(CKC_MAIN_XTAL, XTAL_RATE, 0));
}

static void test_cpu(void)
{
    static const struct {
        uint32_t sel;
        int64_t rate;
    } steps[] = {
        { SEL_FCLK_SLOW, 32000 },        { SEL_FCLK_SLOW, 500 },
        { SEL_FCLK_MAINCK, 24000000 },   { SEL_FCLK_MAINCK, 375000 },
        { SEL_FCLK_CPUPLL, 1000000000 }, { SEL_FCLK_CPUPLL, 500000000 },
        { SEL_FCLK_CPUPLL, 15625000 },   { SEL_FCLK_SYSPLL, 400000000 },
        { SEL_FCLK_SYSPLL, 200000000 },  { SEL_FCLK_SYSPLL, 6250000 },
    };
    uint32_t i;
    uint32_t j;

    ckc_sim_reset();
    start_xtal();
    start_pll(CKC_CPUPLL, 1000000000);
    start_pll(CKC_SYSPLL, 400000000);

    for (i = 0; i < ARRAY_LEN(steps); i++) {
        for (j = 0; j < ARRAY_LEN(steps); j++) {
            CHECK_OK(ckc_set_rate(CKC_FCLK, steps[i].rate, CKC_RATE_F_SRC_CLK(steps[i].sel)));
            CHECK_OK(ckc_set_rate(CKC_MCK0, 200000000, 0));
            CHECK_OK(ckc_set_rate(CKC_FCLK, steps[j].rate, CKC_RATE_F_SRC_CLK(steps[j].sel)));
            CHECK_RATE(CKC_FCLK, steps[j].rate);
            CHECK_EQ(get_mux(CKC_FCLK), steps[j].sel);
            CHECK_EQ(get_rate(CKC_MCK0) <= 200000000, true);
        }
    }

    CHECK_OK(ckc_set_rate(CKC_FCLK, 1000000000, CKC_RATE_F_AUTO));
    CHECK_EQ(get_mux(CKC_FCLK), SEL_FCLK_CPUPLL);
    CHECK_OK(ckc_set_rate(CKC_MCK0, 200000000, 0));
    CHECK_EQ(get_div(CKC_MCK0), 5);
    CHECK_EQ(ckc_div_set_value(CKC_MCK0, 3), -EPERM);  /* 250 MHz */
    CHECK_EQ(ckc_div_set_value(CKC_MCK0, 5), -ERANGE); /* no divisor 6 */

    /* the CPU clock has 16 steps */
    CHECK_OK(ckc_set_rate(CKC_CPU_CLK, 510000000, 0));
    CHECK_RATE(CKC_CPU_CLK, 500000000);
    CHECK_OK(ckc_set_rate(CKC_CPU_CLK, get_rate(CKC_FCLK) / 2 - 1, 0));
    CHECK_RATE(CKC_CPU_CLK, 437500000);
    CHECK_OK(ckc_set_rate(CKC_CPU_CLK, 1000000000, 0));
    CHECK_RATE(CKC_CPU_CLK, 1000000000);
    CHECK_EQ(ckc_set_rate(CKC_CPU_CLK, 1000000, 0), -EPERM);
    CHECK_EQ(ckc_set_enable(CKC_FCLK, false), -ENOENT);
    CHECK_NO_FAULT();
}

/* Without a clock there is no ratio to choose. */
static void test_cpu_without_clock(void)
{
    static const int64_t rates[] = { -1, 0, 1, 1000000000 };
    struct ckc_rate_request request;
    uint32_t i;

    ckc_sim_reset();
    start_xtal();
    CHECK_OK(ckc_set_rate(CKC_MAIN_XTAL, 0, 0));
    CHECK_RATE(CKC_FCLK, 0);
    CHECK_RATE(CKC_CPU_CLK, 0);

    for (i = 0; i < ARRAY_LEN(rates); i++) {
        request.rate = rates[i];
        CHECK_EQ(ckc_determine_rate(CKC_CPU_CLK, &request, 0), rates[i] < 0 ? -ERANGE : -EPERM);
        CHECK_EQ(ckc_set_rate(CKC_CPU_CLK, rates[i], 0), rates[i] < 0 ? -ERANGE : -EPERM);
    }
    CHECK_OK(ckc_set_rate(CKC_MAIN_XTAL, XTAL_RATE, 0));
    CHECK_RATE(CKC_CPU_CLK, XTAL_RATE);
}

static void test_mck(void)
{
    static const struct {
        enum ckc_node_id clk;
        int64_t max_rate;
    } mcks[] = {
        { CKC_MCK1, 200000000 },
        { CKC_MCK3, 266000000 },
        { CKC_MCK4, 400000000 },
    };
    uint32_t i;
    uint32_t j;

    ckc_sim_reset();
    start_xtal();
    start_pll(CKC_SYSPLL, 400000000);
    start_pll(CKC_DDRPLL, 533000000);
    start_pll(CKC_IMGPLL, 266000000);
    CHECK_RATE(CKC_MCK2, 533000000);

    for (i = 0; i < ARRAY_LEN(mcks); i++) {
        CHECK_OK(ckc_set_enable(mcks[i].clk, true));
        CHECK_OK(ckc_set_rate(mcks[i].clk, 1000000000, CKC_RATE_F_AUTO));
        CHECK_RATE(mcks[i].clk, mcks[i].max_rate);

        /* slow source and small divisor to fast source and large divisor, and back */
        for (j = 0; j < 4; j++) {
            CHECK_OK(ckc_set_rate(mcks[i].clk, 24000000, CKC_RATE_F_SRC_CLK(SEL_MAINCK)));
            CHECK_OK(ckc_set_rate(mcks[i].clk, 200000000 >> j, CKC_RATE_F_SRC_CLK(SEL_SYSPLL)));
            CHECK_RATE(mcks[i].clk, 200000000 >> j);
        }
        CHECK_OK(ckc_set_enable(mcks[i].clk, false));
    }
    CHECK_EQ(ckc_div_set_value(CKC_MCK1, 0), -EPERM); /* 400 MHz */
    CHECK_NO_FAULT();
}

/* The limit is checked again for a clock that was set while its source was slow. */
static void test_enable_limit(void)
{
    ckc_sim_reset();
    start_xtal();
    start_pll(CKC_SYSPLL, 200000000);
    CHECK_OK(ckc_set_rate(CKC_MCK1, 200000000, CKC_RATE_F_SRC_CLK(SEL_SYSPLL)));
    CHECK_OK(ckc_set_rate(CKC_SYSPLL, 400000000, 0));
    CHECK_EQ(ckc_set_enable(CKC_MCK1, true), -EPERM);
    CHECK_EQ(is_enabled(CKC_MCK1), false);
    CHECK_OK(ckc_set_rate(CKC_MCK1, 200000000, CKC_RATE_F_SRC_CLK(SEL_SYSPLL)));
    CHECK_OK(ckc_set_enable(CKC_MCK1, true));
}

/* A clock output and a generic clock change while they are on, and stay on. */
static void check_gated(enum ckc_node_id clk)
{
    CHECK_OK(ckc_set_rate(clk, 12000000, CKC_RATE_F_SRC_CLK(SEL_MAINCK)));
    CHECK_OK(ckc_set_enable(clk, true));
    CHECK_OK(ckc_set_rate(clk, 20000000, CKC_RATE_F_SRC_CLK(SEL_SYSPLL)));
    CHECK_EQ(is_enabled(clk), true);
    CHECK_RATE(clk, 20000000);
    CHECK_EQ(get_div(clk), 20);

    /* the rate stays on another source, or takes the next lower one */
    CHECK_OK(ckc_mux_set_value(clk, SEL_MAINCK));
    CHECK_RATE(clk, 12000000);
    CHECK_EQ(ckc_mux_set_value(clk, 4), -ENODEV);
    CHECK_EQ(ckc_mux_set_value(clk, 50), -ERANGE);
    CHECK_OK(ckc_set_enable(clk, false));
    CHECK_EQ(is_enabled(clk), false);
}

/* A clock slower than the largest divisor allows still moves to a fast source. */
static void test_mux_from_slow(void)
{
    ckc_sim_reset();
    start_xtal();
    start_pll(CKC_SYSPLL, 400000000);
    CHECK_OK(ckc_set_parent(CKC_MCK1, CKC_SYSPLL));
    CHECK_EQ(get_div(CKC_MCK1), 64);
    CHECK_OK(ckc_set_parent(CKC_PCK0, CKC_SYSPLL));
    CHECK_EQ(get_div(CKC_PCK0), 256);
}

/* MAINCK and MCK0 give the same rate: the one in use stays, else the lower select value wins. */
static void test_equal_sources(void)
{
    ckc_sim_reset();
    start_xtal();
    CHECK_OK(ckc_set_parent(CKC_MCK1, CKC_MCK0));
    CHECK_OK(ckc_set_rate(CKC_MCK1, XTAL_RATE, 0));
    CHECK_EQ(get_mux(CKC_MCK1), SEL_MCK0);
    CHECK_OK(ckc_mux_set_value(CKC_MCK1, 0));
    CHECK_OK(ckc_set_rate(CKC_MCK1, XTAL_RATE, 0));
    CHECK_EQ(get_mux(CKC_MCK1), SEL_MAINCK);
}

/* A clock whose source is off has no rate to keep, so it keeps its divisor. */
static void test_mux_from_stopped(void)
{
    ckc_sim_reset();
    start_pll(CKC_SYSPLL, 400000000);
    CHECK_OK(ckc_set_rate(CKC_PCK0, 100000000, CKC_RATE_F_SRC_CLK(SEL_SYSPLL)));
    CHECK_OK(ckc_set_enable(CKC_SYSPLL, false));
    CHECK_RATE(CKC_PCK0, 0);
    CHECK_OK(ckc_set_parent(CKC_PCK0, CKC_MAINCK));
    CHECK_EQ(get_div(CKC_PCK0), 4);
    CHECK_RATE(CKC_PCK0, RC_RATE / 4);
}

static void test_gated(void)
{
    ckc_sim_reset();
    start_xtal();
    start_pll(CKC_SYSPLL, 400000000);

    check_gated(CKC_PCK0);
    check_gated(CKC_PCK7);
    check_gated(CKC_GCLK_FLEXCOM0);
    check_gated(CKC_GCLK_SDMMC1);
}

/* Each switch works on its own peripheral only. */
static void test_switches(void)
{
    uint32_t num_on;
    uint32_t id;
    uint32_t i;

    ckc_sim_reset();
    start_xtal();

    for (id = CKC_PCK0; id < (uint32_t)NUM_CKC_NODE; id++) {
        CHECK_EQ(is_enabled((enum ckc_node_id)id), false);
        CHECK_OK(ckc_set_enable((enum ckc_node_id)id, true));
        CHECK_EQ(is_enabled((enum ckc_node_id)id), true);

        num_on = 0;
        for (i = CKC_PCK0; i < (uint32_t)NUM_CKC_NODE; i++) {
            num_on += is_enabled((enum ckc_node_id)i) ? 1U : 0U;
        }
        CHECK_EQ(num_on, 1);
        CHECK_OK(ckc_set_enable((enum ckc_node_id)id, false));
    }
}

/* Rates of generic clocks with a limit below the source */
static void test_gclk_limit(void)
{
    static const enum ckc_node_id gclks[] = {
        CKC_GCLK_ADC, CKC_GCLK_SDMMC0, CKC_GCLK_FLEXCOM0, CKC_GCLK_I2SMCC0, CKC_GCLK_TCPCA,
    };
    uint32_t i;

    ckc_sim_reset();
    start_xtal();
    start_pll(CKC_SYSPLL, 400000000);
    for (i = 0; i < ARRAY_LEN(gclks); i++) {
        CHECK_OK(ckc_set_rate(gclks[i], 1000000000, CKC_RATE_F_AUTO));
        CHECK_OK(ckc_set_enable(gclks[i], true));
        CHECK_EQ(get_rate(gclks[i]) > 0, true);
    }
    CHECK_RATE(CKC_GCLK_ADC, 100000000);
    CHECK_EQ(ckc_div_set_value(CKC_GCLK_ADC, 0), -EPERM);
}

static void test_arguments(void)
{
    ckc_sim_reset();

    CHECK_EQ(ckc_set_rate(CKC_MCK1, 0, 0), -EPERM);
    CHECK_EQ(ckc_set_rate(CKC_FCLK, 0, 0), -EPERM);
    CHECK_EQ(ckc_set_rate(CKC_MCK1, 24000000, CKC_RATE_F_SRC_CLK(SEL_SYSPLL)), -ENODEV);
    CHECK_EQ(ckc_mux_set_value(CKC_FCLK, SEL_FCLK_CPUPLL), -ENODEV);
    CHECK_EQ(ckc_mux_set_value(CKC_FCLK, 4), -ERANGE);
    CHECK_EQ(ckc_set_rate(CKC_PERIPH_UHPHS, 1000000, 0), -ENOENT);
    CHECK_EQ(ckc_set_rate(CKC_MCK2, 1000000, 0), -ENOENT);
    CHECK_EQ(ckc_div_set_value(CKC_PCK0, 256), -ERANGE);
    CHECK_EQ(ckc_div_set_value(CKC_PCK0, UINT32_MAX), -ERANGE);
    CHECK_RATE(CKC_FCLK, RC_RATE);
    CHECK_NO_FAULT();
}

int main(void)
{
    ckc_init();

    test_power_on();
    test_oscillators();
    test_pll_rates();
    test_pll_range();
    test_pll_config();
    test_pll_spread();
    test_pll_io();
    test_pll_io_spread();
    test_pll_max_rate();
    test_cpu();
    test_cpu_without_clock();
    test_mck();
    test_enable_limit();
    test_mux_from_slow();
    test_equal_sources();
    test_mux_from_stopped();
    test_gated();
    test_switches();
    test_gclk_limit();
    test_arguments();

    return test_result();
}
