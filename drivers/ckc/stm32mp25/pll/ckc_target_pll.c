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

#define CKC_MOD_RATE_STEP 100 /* mod_rate counts 0.001 %, the PLL 0.1 % */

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
    int64_t ratio = ((int64_t)cfg->fbdiv << CKC_PLL_FRAC_BITS) + cfg->frac;
    int64_t div = cfg->refdiv * postdiv;

    return div ? ref_rate * ratio / (div << CKC_PLL_FRAC_BITS) : 0;
}

static int64_t ckc_pll_calc_out_rate(int64_t ref_rate, const struct ckc_fracpll_config *cfg)
{
    return ckc_pll_calc_rate(ref_rate, cfg, (int64_t)cfg->postdiv1 * cfg->postdiv2);
}

/* PLL1 is there for CPU1 only, so it has the limit of CPU1. */
static int64_t ckc_pll_get_limit(const struct ckc_clock *clk)
{
    return ckc_pll_is_cpupll(clk) ? CKC_CPU1_MAX_RATE : CKC_PLL_VCO_MAX;
}

/* PLL3 passes its reference clock on after a reset. */
int64_t ckc_pll_clk_get_rate(const struct ckc_clock *clk)
{
    union ckc_pll_config config;
    uint32_t bypass = RCC_PLLCFGR4_BYPASS | RCC_PLLCFGR4_FOUTPOSTDIVEN;

    if (!ckc_pll_is_cpupll(clk) &&
        (ckc_mmio_read32(ckc_pll_addr(clk, RCC_PLLCFGR4)) & bypass) == bypass) {
        return ckc_clock_get_source_rate(clk, 0);
    }
    if (!ckc_pll_clk_get_enable(clk)) {
        return 0;
    }
    ckc_pll_clk_get_config(clk, &config);

    return ckc_pll_calc_out_rate(ckc_clock_get_source_rate(clk, 0), &config.fracpll);
}

int ckc_pll_clk_get_rate_range(const struct ckc_clock *clk, int64_t *min_rate, int64_t *max_rate)
{
    *min_rate = CKC_PLL_VCO_MIN / (CKC_PLL_POSTDIV_MAX * CKC_PLL_POSTDIV_MAX);
    *max_rate = ckc_pll_get_limit(clk);

    return 0;
}

/* Search */

static int64_t ckc_abs_diff(int64_t a, int64_t b)
{
    return a > b ? a - b : b - a;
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

    if (!best->rate || cur_error != best_error) {
        return !best->rate || cur_error < best_error;
    }
    if (!cur->cfg.frac != !best->cfg.frac) {
        return !cur->cfg.frac;
    }
    if (cur->cfg.refdiv != best->cfg.refdiv) {
        return cur->cfg.refdiv < best->cfg.refdiv;
    }

    return cur->vco < best->vco;
}

/*
 * Take the ratio for a VCO rate and return the rate it gives, or 0 when the PLL cannot make it. The
 * ratio is rounded down: a PLL a few Hz too fast would make a clock that asks for the full rate
 * take the next divisor.
 */
static int64_t ckc_pll_calc_ratio(int64_t ref_rate, int64_t vco, bool use_frac,
                                  struct ckc_fracpll_config *cfg)
{
    int64_t ratio = (vco * cfg->refdiv << CKC_PLL_FRAC_BITS) / ref_rate;
    int64_t fbdiv = ratio >> CKC_PLL_FRAC_BITS;
    int64_t frac = use_frac ? ratio & CKC_PLL_FRAC_MAX : 0;

    if (fbdiv < (frac ? CKC_PLL_FRAC_FBDIV_MIN : CKC_PLL_FBDIV_MIN) ||
        fbdiv > (frac ? CKC_PLL_FRAC_FBDIV_MAX : CKC_PLL_FBDIV_MAX)) {
        return 0;
    }
    cfg->fbdiv = (uint16_t)fbdiv;
    cfg->frac = frac;
    vco = ckc_pll_calc_rate(ref_rate, cfg, 1);

    return vco >= CKC_PLL_VCO_MIN ? vco : 0;
}

static int ckc_pll_check_ref(int64_t ref_rate, bool use_frac)
{
    if (!ref_rate) {
        return -ENODATA;
    }

    return ref_rate < (use_frac ? CKC_PLL_FRAC_REF_MIN : CKC_PLL_REF_MIN) ? -EDOM : 0;
}

/*
 * Whole ratios are tried with every reference divider that leaves at least the lowest reference
 * rate behind it, a fraction only without division.
 */
static int ckc_pll_find_setting(const struct ckc_clock *clk, int64_t ref_rate, int64_t rate,
                                struct ckc_pll_choice *best)
{
    bool use_frac = !ckc_pll_is_cpupll(clk) && ref_rate >= CKC_PLL_FRAC_REF_MIN;
    struct ckc_pll_choice cur = { 0 };
    uint32_t postdiv;
    int64_t vco;
    uint8_t refdiv;
    int ret;

    ret = ckc_pll_check_ref(ref_rate, false);
    if (ret) {
        return ret;
    }
    if (rate <= 0) {
        return -EPERM;
    }
    if (rate > ckc_pll_get_limit(clk)) {
        return -EOVERFLOW;
    }

    best->rate = 0;
    for (cur.cfg.postdiv1 = 1; cur.cfg.postdiv1 <= CKC_PLL_POSTDIV_MAX; cur.cfg.postdiv1++) {
        for (cur.cfg.postdiv2 = 1; cur.cfg.postdiv2 <= cur.cfg.postdiv1; cur.cfg.postdiv2++) {
            postdiv = (uint32_t)cur.cfg.postdiv1 * cur.cfg.postdiv2;
            vco = rate * postdiv;
            if (vco < CKC_PLL_VCO_MIN || vco > CKC_PLL_VCO_MAX) {
                continue;
            }

            /* refdiv 0 stands for the setting with a fraction */
            for (refdiv = use_frac ? 0 : 1; refdiv <= CKC_PLL_REFDIV_MAX; refdiv++) {
                cur.cfg.refdiv = refdiv ? refdiv : 1;
                if (ref_rate < CKC_PLL_REF_MIN * cur.cfg.refdiv) {
                    break;
                }
                cur.vco = ckc_pll_calc_ratio(ref_rate, vco, !refdiv, &cur.cfg);
                if (!cur.vco) {
                    continue;
                }
                cur.rate = (uint32_t)cur.vco / postdiv; /* the VCO stays below 2^32 */
                if (ckc_pll_is_better(&cur, best, rate)) {
                    *best = cur;
                }
            }
        }
    }

    return best->rate ? 0 : -EOVERFLOW;
}

int ckc_pll_clk_determine_rate(const struct ckc_clock *clk, struct ckc_rate_request *request)
{
    int64_t ref_rate = ckc_clock_get_source_rate(clk, 0);
    struct ckc_pll_choice choice;
    int ret;

    ret = ckc_pll_find_setting(clk, ref_rate, request->rate, &choice);
    if (ret) {
        return ret;
    }

    request->rate = choice.rate;
    request->best_parent_id = ckc_clock_get_parent(clk, 0);
    request->best_parent_rate = ref_rate;

    return 0;
}

/* Checks */

/* A fraction is not possible with it, and center spread moves the VCO up as well. */
static int ckc_pll_check_spread(int64_t ref_rate, const struct ckc_fracpll_config *cfg)
{
    int64_t pfd = ref_rate / cfg->refdiv;
    int64_t limit = pfd < CKC_PLL_SPREAD_PFD_MAX ? pfd : CKC_PLL_SPREAD_PFD_MAX;
    int64_t vco = ckc_pll_calc_rate(ref_rate, cfg, 1);
    int64_t change = vco * cfg->spread / 1000;

    if (cfg->frac || !cfg->spread || cfg->spread > CKC_PLL_SPREAD_MAX || !cfg->spread_div ||
        cfg->spread_div > CKC_PLL_SPREAD_DIV_MAX) {
        return -EPROTO;
    }
    if (pfd * CKC_PLL_SPREAD_MIN_RATIO > limit * CKC_PLL_SPREAD_POINTS * cfg->spread_div) {
        return -EPROTO;
    }
    if (vco - change < CKC_PLL_VCO_MIN ||
        (!cfg->down_spread && vco + change > CKC_PLL_VCO_MAX)) {
        return -EPROTO;
    }

    return 0;
}

static int ckc_pll_check_config(const struct ckc_clock *clk, const struct ckc_fracpll_config *cfg)
{
    int64_t ref_rate = ckc_clock_get_source_rate(clk, 0);
    int64_t vco;
    int ret;

    if (!cfg->refdiv || cfg->refdiv > CKC_PLL_REFDIV_MAX || !cfg->postdiv1 ||
        cfg->postdiv1 > CKC_PLL_POSTDIV_MAX || !cfg->postdiv2 ||
        cfg->postdiv2 > CKC_PLL_POSTDIV_MAX || cfg->frac < 0 || cfg->frac > CKC_PLL_FRAC_MAX ||
        cfg->fbdiv < (cfg->frac ? CKC_PLL_FRAC_FBDIV_MIN : CKC_PLL_FBDIV_MIN) ||
        cfg->fbdiv > (cfg->frac ? CKC_PLL_FRAC_FBDIV_MAX : CKC_PLL_FBDIV_MAX)) {
        return -EDOM;
    }
    if (ckc_pll_is_cpupll(clk) && (cfg->frac || cfg->spread_en)) {
        return -EOPNOTSUPP;
    }

    ret = ckc_pll_check_ref(ref_rate, cfg->frac || cfg->spread_en);
    if (ret) {
        return ret;
    }

    vco = ckc_pll_calc_rate(ref_rate, cfg, 1);
    if (vco < CKC_PLL_VCO_MIN || vco > CKC_PLL_VCO_MAX ||
        ckc_pll_calc_out_rate(ref_rate, cfg) > ckc_pll_get_limit(clk)) {
        return -EOVERFLOW;
    }

    return cfg->spread_en ? ckc_pll_check_spread(ref_rate, cfg) : 0;
}

/* PLL1 */

static int ckc_cpupll_modify_en(uint32_t clear, uint32_t set)
{
    return ckc_reg_modify(ckc_cpupll_addr(SSC_PLL_EN), clear, set);
}

static int ckc_cpupll_stop(void)
{
    int ret;

    ret = ckc_cpupll_modify_en(SSC_PLL_EN_NRESET_SWPLL, 0);
    ret = ret ? ret : ckc_cpupll_modify_en(SSC_PLL_EN_PLL_EN, 0);

    return ret ? ret : ckc_mmio_poll32(ckc_cpupll_addr(SSC_PLL_EN), SSC_PLL_EN_LOCKP, 0);
}

static int ckc_cpupll_write(const struct ckc_fracpll_config *cfg)
{
    int ret;

    ret = ckc_reg_modify(ckc_cpupll_addr(SSC_PLL_FREQ1),
                         SSC_PLL_FREQ1_FBDIV | SSC_PLL_FREQ1_FREFDIV,
                         ckc_field_prep(SSC_PLL_FREQ1_FBDIV, cfg->fbdiv) |
                             ckc_field_prep(SSC_PLL_FREQ1_FREFDIV, cfg->refdiv));

    return ret ? ret
               : ckc_reg_modify(ckc_cpupll_addr(SSC_PLL_FREQ2),
                                SSC_PLL_FREQ2_POSTDIV1 | SSC_PLL_FREQ2_POSTDIV2,
                                ckc_field_prep(SSC_PLL_FREQ2_POSTDIV1, cfg->postdiv1) |
                                    ckc_field_prep(SSC_PLL_FREQ2_POSTDIV2, cfg->postdiv2));
}

/* The switch of the CPU1 clock stays in reset until the PLL has locked. */
static int ckc_cpupll_start(void)
{
    int ret;

    ret = ckc_cpupll_modify_en(SSC_PLL_EN_NRESET_SWPLL, 0);
    ret = ret ? ret : ckc_cpupll_modify_en(0, SSC_PLL_EN_PLL_EN);
    if (ret) {
        return ret;
    }
    if (ckc_mmio_poll32(ckc_cpupll_addr(SSC_PLL_EN), SSC_PLL_EN_LOCKP, SSC_PLL_EN_LOCKP)) {
        return -ETIMEDOUT;
    }

    return ckc_cpupll_modify_en(0, SSC_PLL_EN_NRESET_SWPLL);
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

    ret = ckc_reg_modify(ckc_pll_addr(clk, 0), RCC_PLLCFGR1_PLLEN, RCC_PLLCFGR1_SSMODRST);
    if (ret) {
        return ret;
    }
    ckc_delay_us(CKC_PLL_RESET_US);

    return ckc_mmio_poll32(ckc_pll_addr(clk, 0), RCC_PLLCFGR1_PLLRDY, 0);
}

static int ckc_fracpll_write(const struct ckc_clock *clk, const struct ckc_fracpll_config *cfg)
{
    uint32_t cfgr3 = ckc_field_prep(RCC_PLLCFGR3_FRACIN, (uint32_t)cfg->frac);
    uint32_t dsm = cfg->frac || cfg->spread_en ? RCC_PLLCFGR4_DSMEN : 0;
    int ret;

    cfgr3 |= cfg->down_spread ? RCC_PLLCFGR3_DOWNSPREAD : 0;
    cfgr3 |= cfg->spread_en ? 0 : RCC_PLLCFGR3_SSCGDIS;
    cfgr3 |= dsm ? RCC_PLLCFGR3_DACEN : 0;

    ret = ckc_reg_modify(ckc_pll_addr(clk, RCC_PLLCFGR2),
                         RCC_PLLCFGR2_FREFDIV | RCC_PLLCFGR2_FBDIV,
                         ckc_field_prep(RCC_PLLCFGR2_FREFDIV, cfg->refdiv) |
                             ckc_field_prep(RCC_PLLCFGR2_FBDIV, cfg->fbdiv));
    if (!ret) {
        ret = ckc_reg_modify(ckc_pll_addr(clk, RCC_PLLCFGR3),
                             RCC_PLLCFGR3_FRACIN | RCC_PLLCFGR3_DOWNSPREAD | RCC_PLLCFGR3_DACEN |
                                 RCC_PLLCFGR3_SSCGDIS,
                             cfgr3);
    }
    if (!ret) {
        ret = ckc_reg_modify(ckc_pll_addr(clk, RCC_PLLCFGR4), RCC_PLLCFGR4_DSMEN, dsm);
    }
    if (!ret) {
        ret = ckc_reg_modify(ckc_pll_addr(clk, RCC_PLLCFGR5),
                             RCC_PLLCFGR5_DIVVAL | RCC_PLLCFGR5_SPREAD,
                             ckc_field_prep(RCC_PLLCFGR5_DIVVAL, cfg->spread_div) |
                                 ckc_field_prep(RCC_PLLCFGR5_SPREAD, cfg->spread));
    }
    if (!ret) {
        ret = ckc_reg_modify(ckc_pll_addr(clk, RCC_PLLCFGR6), RCC_PLLCFGR6_POSTDIV1,
                             cfg->postdiv1);
    }

    return ret ? ret
               : ckc_reg_modify(ckc_pll_addr(clk, RCC_PLLCFGR7), RCC_PLLCFGR7_POSTDIV2,
                                cfg->postdiv2);
}

/*
 * The modulator, which makes the fraction and the spread spectrum, leaves its reset after the first
 * cycles of the PLL. Without them it stays there.
 */
static int ckc_fracpll_start(const struct ckc_clock *clk, bool modulate)
{
    uintptr_t cfgr1 = ckc_pll_addr(clk, 0);
    int ret;

    ret = ckc_reg_modify(ckc_pll_addr(clk, RCC_PLLCFGR4), RCC_PLLCFGR4_BYPASS,
                         RCC_PLLCFGR4_FOUTPOSTDIVEN);
    ret = ret ? ret : ckc_reg_modify(cfgr1, 0, RCC_PLLCFGR1_SSMODRST);
    ret = ret ? ret : ckc_reg_modify(cfgr1, 0, RCC_PLLCFGR1_PLLEN);
    if (!ret && modulate) {
        ckc_delay_us(CKC_PLL_CYCLES_US);
        ret = ckc_reg_modify(cfgr1, RCC_PLLCFGR1_SSMODRST, 0);
    }
    if (ret) {
        return ret;
    }

    return ckc_mmio_poll32(cfgr1, RCC_PLLCFGR1_PLLRDY, RCC_PLLCFGR1_PLLRDY) ? -ETIMEDOUT : 0;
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
        .spread_en = !(cfgr3 & RCC_PLLCFGR3_SSCGDIS),
        .down_spread = (cfgr3 & RCC_PLLCFGR3_DOWNSPREAD) != 0,
        .spread = (uint8_t)ckc_field_get(RCC_PLLCFGR5_SPREAD, cfgr5),
        .spread_div = (uint8_t)ckc_field_get(RCC_PLLCFGR5_DIVVAL, cfgr5),
        .frac = ckc_field_get(RCC_PLLCFGR3_FRACIN, cfgr3),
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
        ret = ckc_fracpll_start(clk, cfg->frac || cfg->spread_en);
    }
    if (ret == -ETIMEDOUT) {
        ckc_pll_stop(clk);
    }

    return ret;
}

/* Can a running PLL take the setting without a stop? */
static bool ckc_pll_is_new_frac(const struct ckc_fracpll_config *old,
                                const struct ckc_fracpll_config *cfg)
{
    return old->frac && cfg->frac && !old->spread_en && !cfg->spread_en &&
           old->fbdiv == cfg->fbdiv && old->refdiv == cfg->refdiv &&
           old->postdiv1 == cfg->postdiv1 && old->postdiv2 == cfg->postdiv2;
}

/* A PLL that is on stops, takes the setting and starts again; one that is off stays off. */
static int ckc_pll_program(const struct ckc_clock *clk, const struct ckc_fracpll_config *cfg)
{
    bool was_on = ckc_pll_clk_get_enable(clk);
    union ckc_pll_config old;
    int ret;

    ckc_pll_clk_get_config(clk, &old);
    if (was_on && ckc_pll_is_new_frac(&old.fracpll, cfg)) {
        return ckc_reg_set_field(ckc_pll_addr(clk, RCC_PLLCFGR3), RCC_PLLCFGR3_FRACIN,
                                 (uint32_t)cfg->frac, 0);
    }

    ret = was_on ? ckc_pll_stop(clk) : 0;
    if (!ret) {
        ret = ckc_pll_is_cpupll(clk) ? ckc_cpupll_write(cfg) : ckc_fracpll_write(clk, cfg);
    }

    return ret || !was_on ? ret : ckc_pll_start(clk, cfg);
}

/* The spread spectrum fits one ratio only, so a new rate turns it off. */
int ckc_pll_clk_set_rate(const struct ckc_clock *clk, int64_t rate)
{
    struct ckc_pll_choice choice;
    int ret;

    ret = ckc_pll_find_setting(clk, ckc_clock_get_source_rate(clk, 0), rate, &choice);

    return ret ? ret : ckc_pll_program(clk, &choice.cfg);
}

int ckc_pll_clk_set_config(const struct ckc_clock *clk, const union ckc_pll_config *config)
{
    int ret;

    ret = ckc_pll_check_config(clk, &config->fracpll);

    return ret ? ret : ckc_pll_program(clk, &config->fracpll);
}

void ckc_pll_clk_get_config(const struct ckc_clock *clk, union ckc_pll_config *config)
{
    if (ckc_pll_is_cpupll(clk)) {
        ckc_cpupll_read(&config->fracpll);
    } else {
        ckc_fracpll_read(clk, &config->fracpll);
    }
}

/*
 * mod_rate is the depth, in steps of 0.1 %; 0 turns the spread spectrum off. sel_pf 0 moves the
 * rate down only, 1 up and down. A PLL that is on stops for the change.
 */
int ckc_pll_clk_set_sscg(const struct ckc_clock *clk, uint32_t mod_rate, uint32_t sel_pf)
{
    struct ckc_fracpll_config *cfg;
    union ckc_pll_config config;
    int64_t period;
    int64_t div;
    int ret;

    if (ckc_pll_is_cpupll(clk)) {
        return -EOPNOTSUPP;
    }
    if (sel_pf > 1 || mod_rate > CKC_PLL_SPREAD_MAX * CKC_MOD_RATE_STEP ||
        (mod_rate && mod_rate < CKC_MOD_RATE_STEP)) {
        return -EPROTO;
    }

    ckc_pll_clk_get_config(clk, &config);
    cfg = &config.fracpll;
    if (!mod_rate) {
        if (!cfg->spread_en) {
            return 0;
        }
        cfg->spread_en = 0;
        cfg->spread = 0;
        return ckc_pll_program(clk, cfg);
    }
    if (!cfg->refdiv) {
        return -EDOM;
    }

    period = (int64_t)CKC_PLL_SPREAD_POINTS * CKC_PLL_SPREAD_FREQ * cfg->refdiv;
    div = (ckc_clock_get_source_rate(clk, 0) + period / 2) / period;
    div = div < 2 ? 2 : div;
    cfg->spread_div = (uint8_t)(div < CKC_PLL_SPREAD_DIV_MAX ? div : CKC_PLL_SPREAD_DIV_MAX);
    cfg->spread = (uint8_t)(mod_rate / CKC_MOD_RATE_STEP);
    cfg->down_spread = !sel_pf;
    cfg->spread_en = 1;

    ret = ckc_pll_check_config(clk, cfg);

    return ret ? ret : ckc_pll_program(clk, cfg);
}

/* A PLL starts only with a setting within the limits. */
int ckc_pll_clk_set_enable(const struct ckc_clock *clk, bool enable)
{
    union ckc_pll_config config;
    int ret;

    if (enable == ckc_pll_clk_get_enable(clk)) {
        return 0;
    }
    if (!enable) {
        return ckc_pll_stop(clk);
    }

    ckc_pll_clk_get_config(clk, &config);
    ret = ckc_pll_check_config(clk, &config.fracpll);

    return ret ? ret : ckc_pll_start(clk, &config.fracpll);
}

bool ckc_pll_clk_get_enable(const struct ckc_clock *clk)
{
    if (ckc_pll_is_cpupll(clk)) {
        return ckc_mmio_read32(ckc_cpupll_addr(SSC_PLL_EN)) & SSC_PLL_EN_PLL_EN;
    }

    return ckc_mmio_read32(ckc_pll_addr(clk, 0)) & RCC_PLLCFGR1_PLLEN;
}
