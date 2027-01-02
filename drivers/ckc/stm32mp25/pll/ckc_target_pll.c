// SPDX-License-Identifier: BSD-3-Clause
/*
 * STM32MP23/25 fractional PLLs.
 *
 * All eight PLLs are the same cell. PLL1 is behind other registers than the rest and works with
 * whole ratios only.
 */

#include "ckc_target_pll_spec.h"
#include "ckc_core.h"
#include "ckc_ctrl.h"
#include "ckc_mmio.h"
#include "ckc_pll.h"
#include "ckc_reg.h"
#include "ckc_target_offset.h"

#define CKC_MOD_RATE_STEP 100U /* mod_rate counts 0.001 %, the PLL 0.1 % */

/* Rate of a setting and how good it is */
struct ckc_pll_choice {
    struct ckc_fracpll_config cfg;
    int64_t vco;
    int64_t rate;
};

static bool ckc_pll_is_cpupll(const struct ckc_clock *clk)
{
    return clk->sfr_type == CKC_PLL_ID_CPUPLL;
}

/* Register of a PLL of the RCC, counted from its first one */
static uintptr_t ckc_pll_addr(const struct ckc_clock *clk, uint32_t offset)
{
    return ckc_clock_get_addr(clk) + offset;
}

static uintptr_t ckc_cpupll_addr(uint32_t offset)
{
    return ckc_mmio_get_base(SSC__SFR) + offset;
}

/* Rates */

/* Below 2^61: the reference stays below 2^26 and fbdiv below 2^10. */
static int64_t ckc_pll_calc_rate(int64_t ref_rate, const struct ckc_fracpll_config *cfg,
                                 int64_t postdiv)
{
    int64_t ratio = ((int64_t)cfg->fbdiv * CKC_PLL_FRAC_ONE) + cfg->frac;
    int64_t div = (int64_t)cfg->refdiv * postdiv;

    return (div != 0) ? ((ref_rate * ratio) / (div * CKC_PLL_FRAC_ONE)) : 0;
}

static int64_t ckc_pll_calc_out_rate(int64_t ref_rate, const struct ckc_fracpll_config *cfg)
{
    return ckc_pll_calc_rate(ref_rate, cfg, (int64_t)cfg->postdiv1 * (int64_t)cfg->postdiv2);
}

/* PLL1 is there for CPU1 only, so it has the limit of CPU1. */
static int64_t ckc_pll_get_limit(const struct ckc_clock *clk)
{
    return ckc_pll_is_cpupll(clk) ? CKC_CPU1_MAX_RATE : CKC_PLL_VCO_MAX;
}

/* PLL3 passes its reference clock on after a reset. */
static bool ckc_pll_is_bypassed(const struct ckc_clock *clk)
{
    uint32_t mask = RCC_PLLCFGR4_BYPASS | RCC_PLLCFGR4_FOUTPOSTDIVEN;
    bool bypassed = false;

    if (!ckc_pll_is_cpupll(clk)) {
        bypassed = (ckc_mmio_read32(ckc_pll_addr(clk, RCC_PLLCFGR4)) & mask) == mask;
    }

    return bypassed;
}

int64_t ckc_pll_clk_get_rate(const struct ckc_clock *clk)
{
    union ckc_pll_config config;
    int64_t rate = 0;

    if (ckc_pll_is_bypassed(clk)) {
        rate = ckc_clock_get_source_rate(clk, 0U);
    } else if (ckc_pll_clk_get_enable(clk)) {
        ckc_pll_clk_get_config(clk, &config);
        rate = ckc_pll_calc_out_rate(ckc_clock_get_source_rate(clk, 0U), &config.fracpll);
    } else {
        /* off */
    }

    return rate;
}

int ckc_pll_clk_get_rate_range(const struct ckc_clock *clk, int64_t *min_rate, int64_t *max_rate)
{
    /* rounded up, or the VCO would be too slow */
    *min_rate = (CKC_PLL_VCO_MIN + CKC_PLL_OUTDIV_MAX - 1) / CKC_PLL_OUTDIV_MAX;
    *max_rate = ckc_pll_get_limit(clk);

    return 0;
}

/* Search */

static int64_t ckc_abs_diff(int64_t a, int64_t b)
{
    return (a > b) ? (a - b) : (b - a);
}

/*
 * The smallest error wins, then a setting without a fraction, then the smallest reference divider,
 * then the slowest VCO.
 */
static bool ckc_pll_is_better(const struct ckc_pll_choice *cur, const struct ckc_pll_choice *best,
                              int64_t rate)
{
    int64_t cur_error = ckc_abs_diff(cur->rate, rate);
    int64_t best_error = ckc_abs_diff(best->rate, rate);
    bool better;

    if ((best->rate == 0) || (cur_error != best_error)) {
        better = (best->rate == 0) || (cur_error < best_error);
    } else if ((cur->cfg.frac == 0) != (best->cfg.frac == 0)) {
        better = (cur->cfg.frac == 0);
    } else if (cur->cfg.refdiv != best->cfg.refdiv) {
        better = (cur->cfg.refdiv < best->cfg.refdiv);
    } else {
        better = (cur->vco < best->vco);
    }

    return better;
}

static bool ckc_pll_is_fbdiv_valid(int64_t fbdiv, int64_t frac)
{
    int64_t min = CKC_PLL_FBDIV_MIN;
    int64_t max = CKC_PLL_FBDIV_MAX;

    if (frac != 0) {
        min = CKC_PLL_FRAC_FBDIV_MIN;
        max = CKC_PLL_FRAC_FBDIV_MAX;
    }

    return (fbdiv >= min) && (fbdiv <= max);
}

/*
 * Take the ratio for a VCO rate and return the rate it gives, or 0 when the PLL cannot make it. The
 * ratio is rounded down: a PLL a few Hz too fast would make a clock that asks for the full rate
 * take the next divisor.
 */
static int64_t ckc_pll_calc_ratio(int64_t ref_rate, int64_t vco, bool use_frac,
                                  struct ckc_fracpll_config *cfg)
{
    int64_t ratio = (vco * (int64_t)cfg->refdiv * CKC_PLL_FRAC_ONE) / ref_rate;
    int64_t fbdiv = ratio / CKC_PLL_FRAC_ONE;
    int64_t frac = use_frac ? (ratio % CKC_PLL_FRAC_ONE) : 0;
    int64_t real_vco = 0;

    if (ckc_pll_is_fbdiv_valid(fbdiv, frac)) {
        cfg->fbdiv = (uint16_t)fbdiv;
        cfg->frac = frac;
        real_vco = ckc_pll_calc_rate(ref_rate, cfg, 1);
    }

    return (real_vco >= CKC_PLL_VCO_MIN) ? real_vco : 0;
}

static int ckc_pll_check_ref(int64_t ref_rate, bool use_frac)
{
    int64_t min_rate = use_frac ? CKC_PLL_FRAC_REF_MIN : CKC_PLL_REF_MIN;
    int ret = 0;

    if (ref_rate == 0) {
        ret = -ENODATA;
    } else if (ref_rate < min_rate) {
        ret = -EDOM;
    } else {
        /* within the limits */
    }

    return ret;
}

/*
 * Whole ratios are tried with every reference divider that leaves at least the lowest reference
 * rate behind it, a fraction only without division. first_refdiv 0 stands for the setting with a
 * fraction.
 */
static void ckc_pll_try_refdivs(int64_t ref_rate, int64_t rate, uint32_t first_refdiv,
                                struct ckc_pll_choice *cur, struct ckc_pll_choice *best)
{
    uint32_t postdiv = (uint32_t)cur->cfg.postdiv1 * cur->cfg.postdiv2;
    int64_t vco = rate * (int64_t)postdiv;
    uint32_t refdiv;
    uint32_t rate32;

    for (refdiv = first_refdiv; refdiv <= CKC_PLL_REFDIV_MAX; refdiv++) {
        cur->cfg.refdiv = (refdiv != 0U) ? (uint8_t)refdiv : (uint8_t)1U;
        if (ref_rate < (CKC_PLL_REF_MIN * (int64_t)cur->cfg.refdiv)) {
            break;
        }
        cur->vco = ckc_pll_calc_ratio(ref_rate, vco, refdiv == 0U, &cur->cfg);
        if (cur->vco != 0) {
            rate32 = (uint32_t)cur->vco / postdiv; /* the VCO stays below 2^32 */
            cur->rate = (int64_t)rate32;
            if (ckc_pll_is_better(cur, best, rate)) {
                *best = *cur;
            }
        }
    }
}

static void ckc_pll_search(int64_t ref_rate, int64_t rate, uint32_t first_refdiv,
                           struct ckc_pll_choice *best)
{
    struct ckc_pll_choice cur = { 0 };
    uint8_t postdiv1;
    uint8_t postdiv2;
    int64_t vco;

    for (postdiv1 = 1U; postdiv1 <= CKC_PLL_POSTDIV_MAX; postdiv1++) {
        for (postdiv2 = 1U; postdiv2 <= postdiv1; postdiv2++) {
            vco = rate * (int64_t)postdiv1 * (int64_t)postdiv2;
            if ((vco >= CKC_PLL_VCO_MIN) && (vco <= CKC_PLL_VCO_MAX)) {
                cur.cfg.postdiv1 = postdiv1;
                cur.cfg.postdiv2 = postdiv2;
                ckc_pll_try_refdivs(ref_rate, rate, first_refdiv, &cur, best);
            }
        }
    }
}

static int ckc_pll_find_setting(const struct ckc_clock *clk, int64_t ref_rate, int64_t rate,
                                struct ckc_pll_choice *best)
{
    bool use_frac = !ckc_pll_is_cpupll(clk) && (ref_rate >= CKC_PLL_FRAC_REF_MIN);
    int ret;

    best->rate = 0;

    ret = ckc_pll_check_ref(ref_rate, false);
    if (ret == 0) {
        if (rate <= 0) {
            ret = -EPERM;
        } else if (rate > ckc_pll_get_limit(clk)) {
            ret = -EOVERFLOW;
        } else {
            ckc_pll_search(ref_rate, rate, use_frac ? 0U : 1U, best);
            if (best->rate != 0) {
                ret = 0;
            } else {
                ret = -EOVERFLOW;
            }
        }
    }

    return ret;
}

int ckc_pll_clk_determine_rate(const struct ckc_clock *clk, struct ckc_rate_request *request)
{
    int64_t ref_rate = ckc_clock_get_source_rate(clk, 0U);
    struct ckc_pll_choice choice;
    int ret;

    ret = ckc_pll_find_setting(clk, ref_rate, request->rate, &choice);
    if (ret == 0) {
        request->rate = choice.rate;
        request->best_parent_id = ckc_clock_get_parent(clk, 0);
        request->best_parent_rate = ref_rate;
    }

    return ret;
}

/* Checks */

/* A fraction is not possible with it, and center spread moves the VCO up as well. */
static int ckc_pll_check_spread(int64_t ref_rate, const struct ckc_fracpll_config *cfg)
{
    int64_t pfd = ref_rate / (int64_t)cfg->refdiv;
    int64_t limit = (pfd < CKC_PLL_SPREAD_PFD_MAX) ? pfd : CKC_PLL_SPREAD_PFD_MAX;
    int64_t period = CKC_PLL_SPREAD_POINTS * (int64_t)cfg->spread_div;
    int64_t vco = ckc_pll_calc_rate(ref_rate, cfg, 1);
    int64_t change = (vco * (int64_t)cfg->spread) / 1000;
    bool in_range = (cfg->frac == 0) && (cfg->spread != 0U) &&
                    (cfg->spread <= CKC_PLL_SPREAD_MAX) && (cfg->spread_div != 0U) &&
                    (cfg->spread_div <= CKC_PLL_SPREAD_DIV_MAX);
    bool slow = (pfd * CKC_PLL_SPREAD_MIN_RATIO) <= (limit * period);
    bool vco_valid = ((vco - change) >= CKC_PLL_VCO_MIN) &&
                     (cfg->down_spread || ((vco + change) <= CKC_PLL_VCO_MAX));

    return (in_range && slow && vco_valid) ? 0 : -EPROTO;
}

static bool ckc_pll_are_dividers_valid(const struct ckc_fracpll_config *cfg)
{
    return (cfg->refdiv != 0U) && (cfg->refdiv <= CKC_PLL_REFDIV_MAX) && (cfg->postdiv1 != 0U) &&
           (cfg->postdiv1 <= CKC_PLL_POSTDIV_MAX) && (cfg->postdiv2 != 0U) &&
           (cfg->postdiv2 <= CKC_PLL_POSTDIV_MAX) && (cfg->frac >= 0) &&
           (cfg->frac <= CKC_PLL_FRAC_MAX) &&
           ckc_pll_is_fbdiv_valid((int64_t)cfg->fbdiv, cfg->frac);
}

/* A fraction and the spread spectrum need the modulator. */
static bool ckc_pll_is_modulated(const struct ckc_fracpll_config *cfg)
{
    return (cfg->frac != 0) || cfg->spread_en;
}

static int ckc_pll_check_config(const struct ckc_clock *clk, const struct ckc_fracpll_config *cfg)
{
    int64_t ref_rate = ckc_clock_get_source_rate(clk, 0U);
    int64_t vco;
    int ret;

    if (!ckc_pll_are_dividers_valid(cfg)) {
        ret = -EDOM;
    } else if (ckc_pll_is_cpupll(clk) && ckc_pll_is_modulated(cfg)) {
        ret = -EOPNOTSUPP;
    } else {
        ret = ckc_pll_check_ref(ref_rate, ckc_pll_is_modulated(cfg));
    }

    if (ret == 0) {
        vco = ckc_pll_calc_rate(ref_rate, cfg, 1);
        if ((vco < CKC_PLL_VCO_MIN) || (vco > CKC_PLL_VCO_MAX) ||
            (ckc_pll_calc_out_rate(ref_rate, cfg) > ckc_pll_get_limit(clk))) {
            ret = -EOVERFLOW;
        } else if (cfg->spread_en) {
            ret = ckc_pll_check_spread(ref_rate, cfg);
        } else {
            /* nothing more to check */
        }
    }

    return ret;
}

/* PLL1 */

static int ckc_cpupll_modify_en(uint32_t clear, uint32_t set)
{
    return ckc_reg_modify(ckc_cpupll_addr(SSC_PLL_EN), clear, set);
}

static int ckc_cpupll_stop(void)
{
    int ret;

    ret = ckc_cpupll_modify_en(SSC_PLL_EN_NRESET_SWPLL, 0U);
    ret = (ret != 0) ? ret : ckc_cpupll_modify_en(SSC_PLL_EN_PLL_EN, 0U);

    return (ret != 0) ? ret : ckc_mmio_poll32(ckc_cpupll_addr(SSC_PLL_EN), SSC_PLL_EN_LOCKP, 0U);
}

static int ckc_cpupll_write(const struct ckc_fracpll_config *cfg)
{
    int ret;

    ret = ckc_reg_modify(ckc_cpupll_addr(SSC_PLL_FREQ1),
                         SSC_PLL_FREQ1_FBDIV | SSC_PLL_FREQ1_FREFDIV,
                         ckc_field_prep(SSC_PLL_FREQ1_FBDIV, cfg->fbdiv) |
                             ckc_field_prep(SSC_PLL_FREQ1_FREFDIV, cfg->refdiv));

    return (ret != 0) ? ret
               : ckc_reg_modify(ckc_cpupll_addr(SSC_PLL_FREQ2),
                                SSC_PLL_FREQ2_POSTDIV1 | SSC_PLL_FREQ2_POSTDIV2,
                                ckc_field_prep(SSC_PLL_FREQ2_POSTDIV1, cfg->postdiv1) |
                                    ckc_field_prep(SSC_PLL_FREQ2_POSTDIV2, cfg->postdiv2));
}

/* The switch of the CPU1 clock stays in reset until the PLL has locked. */
static int ckc_cpupll_start(void)
{
    int ret;

    ret = ckc_cpupll_modify_en(SSC_PLL_EN_NRESET_SWPLL, 0U);
    if (ret == 0) {
        ret = ckc_cpupll_modify_en(0U, SSC_PLL_EN_PLL_EN);
    }
    if (ret == 0) {
        ret = ckc_mmio_poll32(ckc_cpupll_addr(SSC_PLL_EN), SSC_PLL_EN_LOCKP, SSC_PLL_EN_LOCKP);
        ret = (ret != 0) ? -ETIMEDOUT : ckc_cpupll_modify_en(0U, SSC_PLL_EN_NRESET_SWPLL);
    }

    return ret;
}

static void ckc_cpupll_read(struct ckc_fracpll_config *cfg)
{
    uint32_t freq1 = ckc_mmio_read32(ckc_cpupll_addr(SSC_PLL_FREQ1));
    uint32_t freq2 = ckc_mmio_read32(ckc_cpupll_addr(SSC_PLL_FREQ2));

    *cfg = (struct ckc_fracpll_config){
        .pll_id = CKC_PLL_ID_CPUPLL,
        .fbdiv = (uint16_t)ckc_field_get(SSC_PLL_FREQ1_FBDIV, freq1),
        .refdiv = (uint8_t)ckc_field_get(SSC_PLL_FREQ1_FREFDIV, freq1),
        .postdiv1 = (uint8_t)ckc_field_get(SSC_PLL_FREQ2_POSTDIV1, freq2),
        .postdiv2 = (uint8_t)ckc_field_get(SSC_PLL_FREQ2_POSTDIV2, freq2),
    };
}

/* PLL2 to PLL8 */

static int ckc_fracpll_stop(const struct ckc_clock *clk)
{
    int ret;

    ret = ckc_reg_modify(ckc_pll_addr(clk, 0U), RCC_PLLCFGR1_PLLEN, RCC_PLLCFGR1_SSMODRST);
    if (ret == 0) {
        ckc_delay_us(CKC_PLL_RESET_US);
        ret = ckc_mmio_poll32(ckc_pll_addr(clk, 0U), RCC_PLLCFGR1_PLLRDY, 0U);
    }

    return ret;
}

static int ckc_fracpll_write(const struct ckc_clock *clk, const struct ckc_fracpll_config *cfg)
{
    uint32_t cfgr3 = ckc_field_prep(RCC_PLLCFGR3_FRACIN, (uint32_t)cfg->frac);
    uint32_t dsm = ckc_pll_is_modulated(cfg) ? RCC_PLLCFGR4_DSMEN : 0U;
    int ret;

    cfgr3 |= cfg->down_spread ? RCC_PLLCFGR3_DOWNSPREAD : 0U;
    cfgr3 |= cfg->spread_en ? 0U : RCC_PLLCFGR3_SSCGDIS;
    cfgr3 |= (dsm != 0U) ? RCC_PLLCFGR3_DACEN : 0U;

    ret = ckc_reg_modify(ckc_pll_addr(clk, RCC_PLLCFGR2),
                         RCC_PLLCFGR2_FREFDIV | RCC_PLLCFGR2_FBDIV,
                         ckc_field_prep(RCC_PLLCFGR2_FREFDIV, cfg->refdiv) |
                             ckc_field_prep(RCC_PLLCFGR2_FBDIV, cfg->fbdiv));
    if (ret == 0) {
        ret = ckc_reg_modify(ckc_pll_addr(clk, RCC_PLLCFGR3),
                             RCC_PLLCFGR3_FRACIN | RCC_PLLCFGR3_DOWNSPREAD | RCC_PLLCFGR3_DACEN |
                                 RCC_PLLCFGR3_SSCGDIS,
                             cfgr3);
    }
    if (ret == 0) {
        ret = ckc_reg_modify(ckc_pll_addr(clk, RCC_PLLCFGR4), RCC_PLLCFGR4_DSMEN, dsm);
    }
    if (ret == 0) {
        ret = ckc_reg_modify(ckc_pll_addr(clk, RCC_PLLCFGR5),
                             RCC_PLLCFGR5_DIVVAL | RCC_PLLCFGR5_SPREAD,
                             ckc_field_prep(RCC_PLLCFGR5_DIVVAL, cfg->spread_div) |
                                 ckc_field_prep(RCC_PLLCFGR5_SPREAD, cfg->spread));
    }
    if (ret == 0) {
        ret = ckc_reg_modify(ckc_pll_addr(clk, RCC_PLLCFGR6), RCC_PLLCFGR6_POSTDIV1,
                             cfg->postdiv1);
    }

    return (ret != 0) ? ret
               : ckc_reg_modify(ckc_pll_addr(clk, RCC_PLLCFGR7), RCC_PLLCFGR7_POSTDIV2,
                                cfg->postdiv2);
}

/*
 * The modulator, which makes the fraction and the spread spectrum, leaves its reset after the first
 * cycles of the PLL. Without them it stays there.
 */
static int ckc_fracpll_start(const struct ckc_clock *clk, bool modulate)
{
    uintptr_t cfgr1 = ckc_pll_addr(clk, 0U);
    int ret;

    ret = ckc_reg_modify(ckc_pll_addr(clk, RCC_PLLCFGR4), RCC_PLLCFGR4_BYPASS,
                         RCC_PLLCFGR4_FOUTPOSTDIVEN);
    ret = (ret != 0) ? ret : ckc_reg_modify(cfgr1, 0U, RCC_PLLCFGR1_SSMODRST);
    ret = (ret != 0) ? ret : ckc_reg_modify(cfgr1, 0U, RCC_PLLCFGR1_PLLEN);
    if ((ret == 0) && modulate) {
        ckc_delay_us(CKC_PLL_CYCLES_US);
        ret = ckc_reg_modify(cfgr1, RCC_PLLCFGR1_SSMODRST, 0U);
    }
    if (ret == 0) {
        if (ckc_mmio_poll32(cfgr1, RCC_PLLCFGR1_PLLRDY, RCC_PLLCFGR1_PLLRDY) != 0) {
            ret = -ETIMEDOUT;
        }
    }

    return ret;
}

static void ckc_fracpll_read(const struct ckc_clock *clk, struct ckc_fracpll_config *cfg)
{
    uint32_t cfgr2 = ckc_mmio_read32(ckc_pll_addr(clk, RCC_PLLCFGR2));
    uint32_t cfgr3 = ckc_mmio_read32(ckc_pll_addr(clk, RCC_PLLCFGR3));
    uint32_t cfgr5 = ckc_mmio_read32(ckc_pll_addr(clk, RCC_PLLCFGR5));
    uint32_t cfgr6 = ckc_mmio_read32(ckc_pll_addr(clk, RCC_PLLCFGR6));
    uint32_t cfgr7 = ckc_mmio_read32(ckc_pll_addr(clk, RCC_PLLCFGR7));

    *cfg = (struct ckc_fracpll_config){
        .pll_id = CKC_PLL_ID_FRACPLL,
        .fbdiv = (uint16_t)ckc_field_get(RCC_PLLCFGR2_FBDIV, cfgr2),
        .refdiv = (uint8_t)ckc_field_get(RCC_PLLCFGR2_FREFDIV, cfgr2),
        .postdiv1 = (uint8_t)ckc_field_get(RCC_PLLCFGR6_POSTDIV1, cfgr6),
        .postdiv2 = (uint8_t)ckc_field_get(RCC_PLLCFGR7_POSTDIV2, cfgr7),
        .spread_en = (cfgr3 & RCC_PLLCFGR3_SSCGDIS) == 0U,
        .down_spread = (cfgr3 & RCC_PLLCFGR3_DOWNSPREAD) != 0U,
        .spread = (uint8_t)ckc_field_get(RCC_PLLCFGR5_SPREAD, cfgr5),
        .spread_div = (uint8_t)ckc_field_get(RCC_PLLCFGR5_DIVVAL, cfgr5),
        .frac = (int64_t)ckc_field_get(RCC_PLLCFGR3_FRACIN, cfgr3),
    };
}

/* Changes */

static int ckc_pll_stop(const struct ckc_clock *clk)
{
    return ckc_pll_is_cpupll(clk) ? ckc_cpupll_stop() : ckc_fracpll_stop(clk);
}

/* A PLL that does not lock is off again. */
static int ckc_pll_start(const struct ckc_clock *clk, const struct ckc_fracpll_config *cfg)
{
    int ret;

    if (ckc_pll_is_cpupll(clk)) {
        ret = ckc_cpupll_start();
    } else {
        ret = ckc_fracpll_start(clk, ckc_pll_is_modulated(cfg));
    }
    if (ret == -ETIMEDOUT) {
        (void)ckc_pll_stop(clk);
    }

    return ret;
}

/* Can a running PLL take the setting without a stop? */
static bool ckc_pll_is_new_frac(const struct ckc_fracpll_config *old,
                                const struct ckc_fracpll_config *cfg)
{
    return (old->frac != 0) && (cfg->frac != 0) && !old->spread_en && !cfg->spread_en &&
           (old->fbdiv == cfg->fbdiv) && (old->refdiv == cfg->refdiv) &&
           (old->postdiv1 == cfg->postdiv1) && (old->postdiv2 == cfg->postdiv2);
}

static int ckc_pll_restart(const struct ckc_clock *clk, const struct ckc_fracpll_config *cfg,
                           bool was_on)
{
    int ret;

    ret = was_on ? ckc_pll_stop(clk) : 0;
    if (ret == 0) {
        ret = ckc_pll_is_cpupll(clk) ? ckc_cpupll_write(cfg) : ckc_fracpll_write(clk, cfg);
    }

    return ((ret != 0) || !was_on) ? ret : ckc_pll_start(clk, cfg);
}

/* A PLL that is on stops, takes the setting and starts again; one that is off stays off. */
static int ckc_pll_program(const struct ckc_clock *clk, const struct ckc_fracpll_config *cfg)
{
    bool was_on = ckc_pll_clk_get_enable(clk);
    union ckc_pll_config old;
    int ret;

    ckc_pll_clk_get_config(clk, &old);
    if (was_on && ckc_pll_is_new_frac(&old.fracpll, cfg)) {
        ret = ckc_reg_set_field(ckc_pll_addr(clk, RCC_PLLCFGR3), RCC_PLLCFGR3_FRACIN,
                                (uint32_t)cfg->frac, 0U);
    } else {
        ret = ckc_pll_restart(clk, cfg, was_on);
    }

    return ret;
}

/* The spread spectrum fits one ratio only, so a new rate turns it off. */
int ckc_pll_clk_set_rate(const struct ckc_clock *clk, int64_t rate)
{
    struct ckc_pll_choice choice;
    int ret;

    ret = ckc_pll_find_setting(clk, ckc_clock_get_source_rate(clk, 0U), rate, &choice);

    return (ret != 0) ? ret : ckc_pll_program(clk, &choice.cfg);
}

int ckc_pll_clk_set_config(const struct ckc_clock *clk, const union ckc_pll_config *config)
{
    int ret;

    ret = ckc_pll_check_config(clk, &config->fracpll);

    return (ret != 0) ? ret : ckc_pll_program(clk, &config->fracpll);
}

void ckc_pll_clk_get_config(const struct ckc_clock *clk, union ckc_pll_config *config)
{
    if (ckc_pll_is_cpupll(clk)) {
        ckc_cpupll_read(&config->fracpll);
    } else {
        ckc_fracpll_read(clk, &config->fracpll);
    }
}

static int ckc_pll_start_spread(const struct ckc_clock *clk, uint32_t mod_rate, bool down,
                                struct ckc_fracpll_config *cfg)
{
    int64_t period = CKC_PLL_SPREAD_POINTS * CKC_PLL_SPREAD_FREQ * (int64_t)cfg->refdiv;
    int ret = -EDOM;
    int64_t div;

    if (period != 0) {
        div = (ckc_clock_get_source_rate(clk, 0U) + (period / 2)) / period;
        if (div < CKC_PLL_SPREAD_DIV_MIN) {
            div = CKC_PLL_SPREAD_DIV_MIN;
        }
        cfg->spread_div = (div < (int64_t)CKC_PLL_SPREAD_DIV_MAX) ? (uint8_t)div
                                                                  : (uint8_t)CKC_PLL_SPREAD_DIV_MAX;
        cfg->spread = (uint8_t)(mod_rate / CKC_MOD_RATE_STEP);
        cfg->down_spread = down;
        cfg->spread_en = true;

        ret = ckc_pll_check_config(clk, cfg);
        if (ret == 0) {
            ret = ckc_pll_program(clk, cfg);
        }
    }

    return ret;
}

static int ckc_pll_stop_spread(const struct ckc_clock *clk, struct ckc_fracpll_config *cfg)
{
    int ret = 0;

    if (cfg->spread_en) {
        cfg->spread_en = false;
        cfg->spread = 0U;
        ret = ckc_pll_program(clk, cfg);
    }

    return ret;
}

/*
 * mod_rate is the depth, in steps of 0.1 %; 0 turns the spread spectrum off. sel_pf 0 moves the
 * rate down only, 1 up and down. A PLL that is on stops for the change.
 */
int ckc_pll_clk_set_sscg(const struct ckc_clock *clk, uint32_t mod_rate, uint32_t sel_pf)
{
    union ckc_pll_config config;
    int ret;

    if (ckc_pll_is_cpupll(clk)) {
        ret = -EOPNOTSUPP;
    } else if ((sel_pf > 1U) || (mod_rate > (CKC_PLL_SPREAD_MAX * CKC_MOD_RATE_STEP)) ||
               ((mod_rate != 0U) && (mod_rate < CKC_MOD_RATE_STEP))) {
        ret = -EPROTO;
    } else {
        ckc_pll_clk_get_config(clk, &config);
        ret = (mod_rate != 0U)
                  ? ckc_pll_start_spread(clk, mod_rate, sel_pf == 0U, &config.fracpll)
                  : ckc_pll_stop_spread(clk, &config.fracpll);
    }

    return ret;
}

/* A PLL starts only with a setting within the limits. */
int ckc_pll_clk_set_enable(const struct ckc_clock *clk, bool enable)
{
    union ckc_pll_config config;
    int ret;

    if (enable == ckc_pll_clk_get_enable(clk)) {
        ret = 0;
    } else if (enable) {
        ckc_pll_clk_get_config(clk, &config);
        ret = ckc_pll_check_config(clk, &config.fracpll);
        if (ret == 0) {
            ret = ckc_pll_start(clk, &config.fracpll);
        }
    } else {
        ret = ckc_pll_stop(clk);
    }

    return ret;
}

bool ckc_pll_clk_get_enable(const struct ckc_clock *clk)
{
    bool cpupll = ckc_pll_is_cpupll(clk);
    uintptr_t addr = cpupll ? ckc_cpupll_addr(SSC_PLL_EN) : ckc_pll_addr(clk, 0U);
    uint32_t mask = cpupll ? SSC_PLL_EN_PLL_EN : RCC_PLLCFGR1_PLLEN;

    return (ckc_mmio_read32(addr) & mask) != 0U;
}
