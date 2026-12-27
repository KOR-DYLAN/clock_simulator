// SPDX-License-Identifier: BSD-3-Clause
/*
 * SAMA7G5 fractional PLLs.
 *
 * The seven PLLs share one register window, so every access selects the PLL first and holds the
 * lock until it is done with the window.
 */

#include "ckc_target_pll.h"
#include "ckc_target_pll_spec.h"
#include "ckc_core.h"
#include "ckc_ctrl.h"
#include "ckc_mmio.h"
#include "ckc_pll.h"
#include "ckc_target_offset.h"

#define CKC_MOD_RATE_ONE 100000 /* mod_rate counts 0.001 % */

/* Registers of one PLL */
struct ckc_pll_regs {
    uint32_t ctrl0;
    uint32_t ctrl1;
    uint32_t ssr;
};

/* Setting without spread spectrum; the ratio is mul * 2^22 + frac. */
struct ckc_pll_setting {
    int64_t ratio;
    int64_t div;
    int64_t rate;
};

static const int64_t ckc_pll_max_rate[CKC_NUM_PLLS] = {
    CKC_PLL_CPU_MAX,  CKC_PLL_SYS_MAX,   CKC_PLL_DDR_MAX, CKC_PLL_IMG_MAX,
    CKC_PLL_BAUD_MAX, CKC_PLL_AUDIO_MAX, CKC_PLL_ETH_MAX,
};

/* Register window; call these with the lock held. */

static uintptr_t ckc_pll_base(void)
{
    return ckc_mmio_get_base(PMC__SFR);
}

/* The start-up time in the same register may only change while all PLLs are off, so keep it. */
static int ckc_pll_write_updt(uint32_t pll, uint32_t update)
{
    uintptr_t addr = ckc_pll_base() + PMC_PLL_UPDT;
    uint32_t val = (ckc_mmio_read32(addr) & PMC_PLL_UPDT_STUPTIM) | pll;

    return ckc_mmio_write32(addr, val | update, PMC_PLL_UPDT_STUPTIM | PMC_PLL_UPDT_ID);
}

static void ckc_pll_load(uint32_t pll, struct ckc_pll_regs *regs)
{
    uintptr_t base = ckc_pll_base();

    ckc_pll_write_updt(pll, 0);
    regs->ctrl0 = ckc_mmio_read32(base + PMC_PLL_CTRL0);
    regs->ctrl1 = ckc_mmio_read32(base + PMC_PLL_CTRL1);
    regs->ssr = ckc_mmio_read32(base + PMC_PLL_SSR);
}

/* Write the registers of the selected PLL and let it take them over. */
static int ckc_pll_store(uint32_t pll, const struct ckc_pll_regs *regs)
{
    uintptr_t base = ckc_pll_base();
    int ret;

    ret = ckc_mmio_write32(base + PMC_PLL_ACR, CKC_PLL_ACR_VAL, CKC_PLL_ACR_VAL);
    if (!ret) {
        ret = ckc_mmio_write32(base + PMC_PLL_CTRL1, regs->ctrl1,
                               PMC_PLL_CTRL1_MUL | PMC_PLL_CTRL1_FRACR);
    }
    if (!ret) {
        ret = ckc_mmio_write32(base + PMC_PLL_CTRL0, regs->ctrl0, regs->ctrl0);
    }
    if (!ret) {
        ret = ckc_mmio_write32(base + PMC_PLL_SSR, regs->ssr, regs->ssr);
    }

    return ret ? ret : ckc_pll_write_updt(pll, PMC_PLL_UPDT_UPDATE);
}

/* The same with the lock taken here */

static void ckc_pll_read_regs(uint32_t pll, struct ckc_pll_regs *regs)
{
    ckc_lock();
    ckc_pll_load(pll, regs);
    ckc_unlock();
}

static int ckc_pll_write_regs(uint32_t pll, const struct ckc_pll_regs *regs)
{
    int ret;

    ckc_lock();
    ret = ckc_pll_write_updt(pll, 0);
    if (!ret) {
        ret = ckc_pll_store(pll, regs);
    }
    ckc_unlock();

    return ret;
}

/* Rates */

static int64_t ckc_pll_calc_rate(int64_t ref_rate, int64_t ratio, int64_t div)
{
    /* below 2^56: the reference stays below 2^26 and the ratio is at most 2^30 */
    return ref_rate * ratio / (div << CKC_PLL_FRAC_BITS);
}

static int64_t ckc_pll_get_ratio(const struct ckc_pll_regs *regs)
{
    return (((int64_t)ckc_field_get(PMC_PLL_CTRL1_MUL, regs->ctrl1) + 1) << CKC_PLL_FRAC_BITS) +
           (int64_t)ckc_field_get(PMC_PLL_CTRL1_FRACR, regs->ctrl1);
}

static int64_t ckc_pll_get_div(const struct ckc_pll_regs *regs)
{
    return (int64_t)ckc_field_get(PMC_PLL_CTRL0_DIVPMC, regs->ctrl0) + 1;
}

/* 0 for a PLL that was never set: its core would run far below the limit. */
static int64_t ckc_pll_calc_reg_rate(int64_t ref_rate, const struct ckc_pll_regs *regs,
                                     int64_t div)
{
    int64_t ratio = ckc_pll_get_ratio(regs);

    if (ckc_pll_calc_rate(ref_rate, ratio, 1) < CKC_PLL_CORE_MIN) {
        return 0;
    }

    return ckc_pll_calc_rate(ref_rate, ratio, div);
}

/* 0 while the PLL is off */
static int64_t ckc_pll_read_rate(const struct ckc_clock *clk, bool core)
{
    struct ckc_pll_regs regs;

    ckc_pll_read_regs(clk->bit, &regs);
    if (!(regs.ctrl0 & PMC_PLL_CTRL0_ENPLL)) {
        return 0;
    }

    return ckc_pll_calc_reg_rate(ckc_clock_get_source_rate(clk, 0), &regs,
                                 core ? 1 : ckc_pll_get_div(&regs));
}

int64_t ckc_pll_get_core_rate(const struct ckc_clock *clk)
{
    return ckc_pll_read_rate(clk, true);
}

int64_t ckc_pll_clk_get_rate(const struct ckc_clock *clk)
{
    return ckc_pll_read_rate(clk, false);
}

int ckc_pll_clk_get_rate_range(const struct ckc_clock *clk, int64_t *min_rate, int64_t *max_rate)
{
    *min_rate = CKC_PLL_CORE_MIN / CKC_PLL_DIV_MAX;
    *max_rate = ckc_pll_max_rate[clk->bit];

    return 0;
}

static int ckc_pll_check_ref(int64_t ref_rate)
{
    if (!ref_rate) {
        return -ENODATA;
    }

    return ref_rate < CKC_PLL_REF_MIN || ref_rate > CKC_PLL_REF_MAX ? -EDOM : 0;
}

/*
 * Every divisor that keeps the core in its range is tried. The ratio is rounded down: a PLL a
 * few Hz too fast would make a clock that asks for the full rate take the next divisor. The
 * smallest error wins, then a ratio without a fraction, then the fastest core.
 */
static int ckc_pll_find_setting(const struct ckc_clock *clk, int64_t ref_rate, int64_t rate,
                                struct ckc_pll_setting *best)
{
    int64_t max_rate = ckc_pll_max_rate[clk->bit];
    struct ckc_pll_setting cur;
    int64_t best_error = 0;
    int64_t error;
    int64_t core;
    int ret;

    ret = ckc_pll_check_ref(ref_rate);
    if (ret) {
        return ret;
    }
    if (rate <= 0) {
        return -EPERM;
    }

    best->rate = 0;
    for (cur.div = 1; cur.div <= CKC_PLL_DIV_MAX && rate <= max_rate; cur.div++) {
        core = rate * cur.div;
        if (core < CKC_PLL_CORE_MIN) {
            continue;
        }
        if (core > CKC_PLL_CORE_MAX) {
            break;
        }

        cur.ratio = (core << CKC_PLL_FRAC_BITS) / ref_rate;
        if (cur.ratio * ref_rate < (CKC_PLL_CORE_MIN << CKC_PLL_FRAC_BITS)) {
            cur.ratio++;
        }
        cur.rate = ckc_pll_calc_rate(ref_rate, cur.ratio, cur.div);
        error = cur.rate > rate ? cur.rate - rate : rate - cur.rate;

        if (!best->rate || error < best_error ||
            (error == best_error &&
             (!(cur.ratio & CKC_PLL_FRAC_MAX) || (best->ratio & CKC_PLL_FRAC_MAX)))) {
            *best = cur;
            best_error = error;
        }
    }

    return best->rate ? 0 : -EOVERFLOW;
}

int ckc_pll_clk_determine_rate(const struct ckc_clock *clk, struct ckc_rate_request *request)
{
    int64_t ref_rate = ckc_clock_get_source_rate(clk, 0);
    struct ckc_pll_setting setting;
    int ret;

    ret = ckc_pll_find_setting(clk, ref_rate, request->rate, &setting);
    if (ret) {
        return ret;
    }

    request->rate = setting.rate;
    request->best_parent_id = ckc_clock_get_parent(clk, 0);
    request->best_parent_rate = ref_rate;

    return 0;
}

/* Changes */

static int ckc_pll_wait_lock(uint32_t pll)
{
    ckc_delay_us(CKC_PLL_START_US);

    return ckc_mmio_poll32(ckc_pll_base() + PMC_PLL_ISR0, PMC_PLL_ISR0_LOCK(pll),
                           PMC_PLL_ISR0_LOCK(pll))
               ? -ETIMEDOUT
               : 0;
}

/* The modulation has to stop at the full ratio before anything else may change. */
static int ckc_pll_stop_spread(const struct ckc_clock *clk, struct ckc_pll_regs *regs)
{
    int64_t cycles = 2 * (int64_t)ckc_field_get(PMC_PLL_SSR_NSTEP, regs->ssr);
    int64_t ref_rate;
    int ret;

    if (!(regs->ssr & PMC_PLL_SSR_ENSPREAD)) {
        return 0;
    }
    ref_rate = ckc_clock_get_source_rate(clk, 0);

    regs->ssr &= ~PMC_PLL_SSR_ENSPREAD;
    ret = ckc_pll_write_regs(clk->bit, regs);
    if (!ret && ref_rate) {
        ckc_delay_us((uint32_t)(cycles * 1000000 / ref_rate + 1));
    }

    return ret;
}

static bool ckc_pll_io_is_on(const struct ckc_pll_regs *regs)
{
    return (regs->ctrl0 & (PMC_PLL_CTRL0_ENIOPLLCK | PMC_PLL_CTRL0_DIVIO)) != 0;
}

/* Raise the divisor of the pin when it would exceed its limit. */
static void ckc_pll_limit_io(struct ckc_pll_regs *regs, int64_t core_rate)
{
    uint32_t min_div = (uint32_t)((core_rate + CKC_PLL_IO_MAX - 1) / CKC_PLL_IO_MAX);

    if (ckc_pll_io_is_on(regs) && ckc_field_get(PMC_PLL_CTRL0_DIVIO, regs->ctrl0) + 1 < min_div) {
        regs->ctrl0 = (regs->ctrl0 & ~PMC_PLL_CTRL0_DIVIO) |
                      ckc_field_prep(PMC_PLL_CTRL0_DIVIO, min_div - 1);
    }
}

/*
 * New ratio and divisor, and the modulation in ssr. All fields reach the PLL in one update, so the
 * output never combines an old and a new one. A PLL that is off stays off.
 */
static int ckc_pll_program(const struct ckc_clock *clk, int64_t ref_rate, int64_t ratio,
                           int64_t div, uint32_t ssr)
{
    struct ckc_pll_regs regs;
    int ret;

    ckc_pll_read_regs(clk->bit, &regs);
    ret = ckc_pll_stop_spread(clk, &regs);
    if (ret) {
        return ret;
    }

    regs.ctrl1 = ckc_field_prep(PMC_PLL_CTRL1_MUL, (uint32_t)(ratio >> CKC_PLL_FRAC_BITS) - 1) |
                 (uint32_t)(ratio & CKC_PLL_FRAC_MAX);
    regs.ctrl0 = (regs.ctrl0 & ~PMC_PLL_CTRL0_DIVPMC) |
                 ckc_field_prep(PMC_PLL_CTRL0_DIVPMC, (uint32_t)div - 1);
    regs.ssr = ssr & ~PMC_PLL_SSR_ENSPREAD;

    ckc_pll_limit_io(&regs, ckc_pll_calc_rate(ref_rate, ratio, 1));

    ret = ckc_pll_write_regs(clk->bit, &regs);
    if (ret || !(regs.ctrl0 & PMC_PLL_CTRL0_ENPLL)) {
        return ret;
    }

    ret = ckc_pll_wait_lock(clk->bit);
    if (ret || !(ssr & PMC_PLL_SSR_ENSPREAD)) {
        return ret;
    }

    regs.ssr = ssr;

    return ckc_pll_write_regs(clk->bit, &regs);
}

/* The spread spectrum fits one ratio only, so a new rate turns it off. */
int ckc_pll_clk_set_rate(const struct ckc_clock *clk, int64_t rate)
{
    int64_t ref_rate = ckc_clock_get_source_rate(clk, 0);
    struct ckc_pll_setting setting;
    int ret;

    ret = ckc_pll_find_setting(clk, ref_rate, rate, &setting);

    return ret ? ret : ckc_pll_program(clk, ref_rate, setting.ratio, setting.div, 0);
}

static int ckc_pll_check_setting(const struct ckc_clock *clk, int64_t ref_rate, int64_t ratio,
                                 int64_t div)
{
    int ret;

    ret = ckc_pll_check_ref(ref_rate);
    if (ret) {
        return ret;
    }

    if (ref_rate * ratio < (CKC_PLL_CORE_MIN << CKC_PLL_FRAC_BITS) ||
        ref_rate * ratio > (CKC_PLL_CORE_MAX << CKC_PLL_FRAC_BITS) ||
        ckc_pll_calc_rate(ref_rate, ratio, div) > ckc_pll_max_rate[clk->bit]) {
        return -EOVERFLOW;
    }

    return 0;
}

int ckc_pll_clk_set_config(const struct ckc_clock *clk, const union ckc_pll_config *config)
{
    const struct ckc_fracpll_config *cfg = &config->fracpll;
    int64_t depth = (int64_t)CKC_PLL_SPREAD_UNIT * cfg->spread_step * cfg->spread_nstep;
    int64_t ratio = ((int64_t)cfg->mul << CKC_PLL_FRAC_BITS) + cfg->frac;
    int64_t ref_rate = ckc_clock_get_source_rate(clk, 0);
    uint32_t ssr;
    int ret;

    if (!cfg->mul || cfg->mul > CKC_PLL_MUL_MAX || !cfg->div || cfg->div > CKC_PLL_DIV_MAX ||
        cfg->frac < 0 || cfg->frac > CKC_PLL_FRAC_MAX) {
        return -EDOM;
    }

    ret = ckc_pll_check_setting(clk, ref_rate, ratio, cfg->div);
    if (ret) {
        return ret;
    }

    ssr = ckc_field_prep(PMC_PLL_SSR_STEP, cfg->spread_step) |
          ckc_field_prep(PMC_PLL_SSR_NSTEP, cfg->spread_nstep);
    if (cfg->spread_en) {
        if (!depth || depth > cfg->frac || !ckc_pll_clk_get_enable(clk)) {
            return -EPROTO;
        }
        ssr |= PMC_PLL_SSR_ENSPREAD;
    }

    return ckc_pll_program(clk, ref_rate, ratio, cfg->div, ssr);
}

void ckc_pll_clk_get_config(const struct ckc_clock *clk, union ckc_pll_config *config)
{
    struct ckc_pll_regs regs;

    ckc_pll_read_regs(clk->bit, &regs);

    config->fracpll = (struct ckc_fracpll_config){
        .pll_id = CKC_PLL_ID_FRACPLL,
        .mul = (uint16_t)(ckc_field_get(PMC_PLL_CTRL1_MUL, regs.ctrl1) + 1),
        .div = (uint16_t)(ckc_field_get(PMC_PLL_CTRL0_DIVPMC, regs.ctrl0) + 1),
        .spread_en = (regs.ssr & PMC_PLL_SSR_ENSPREAD) != 0,
        .spread_nstep = (uint8_t)ckc_field_get(PMC_PLL_SSR_NSTEP, regs.ssr),
        .spread_step = (uint16_t)ckc_field_get(PMC_PLL_SSR_STEP, regs.ssr),
        .frac = ckc_field_get(PMC_PLL_CTRL1_FRACR, regs.ctrl1),
    };
}

/*
 * The rate moves down from the set one by mod_rate. The hardware takes this from the fraction only,
 * so the depth is cut to the fraction in use, and a ratio without a fraction gives -EPROTO. A
 * sweep down and up lasts 2 * NSTEP reference cycles. There is one profile, sel_pf 0.
 */
int ckc_pll_clk_set_sscg(const struct ckc_clock *clk, uint32_t mod_rate, uint32_t sel_pf)
{
    struct ckc_pll_regs regs;
    int64_t depth;
    int64_t nstep;
    int64_t step;
    int64_t frac;
    int ret;

    if (sel_pf) {
        return -EPROTO;
    }

    ckc_pll_read_regs(clk->bit, &regs);

    if (!mod_rate) {
        ret = ckc_pll_stop_spread(clk, &regs);
        if (ret) {
            return ret;
        }
        regs.ssr = 0;
        return ckc_pll_write_regs(clk->bit, &regs);
    }

    if (!(regs.ctrl0 & PMC_PLL_CTRL0_ENPLL)) {
        return -EPROTO;
    }

    frac = ckc_field_get(PMC_PLL_CTRL1_FRACR, regs.ctrl1);
    depth = ckc_pll_get_ratio(&regs) * (int64_t)mod_rate / CKC_MOD_RATE_ONE;
    depth = (depth < frac ? depth : frac) / CKC_PLL_SPREAD_UNIT;
    if (!depth) {
        return -EPROTO;
    }

    nstep = ckc_clock_get_source_rate(clk, 0) / (2 * CKC_PLL_SPREAD_FREQ);
    nstep = nstep < CKC_PLL_SPREAD_NSTEP_MAX ? nstep : CKC_PLL_SPREAD_NSTEP_MAX;
    nstep = nstep < depth ? nstep : depth;
    if (!nstep) {
        return -ENODATA;
    }
    step = depth / nstep;
    step = step < CKC_PLL_SPREAD_STEP_MAX ? step : CKC_PLL_SPREAD_STEP_MAX;

    ret = ckc_pll_stop_spread(clk, &regs);
    if (ret) {
        return ret;
    }
    regs.ssr = ckc_field_prep(PMC_PLL_SSR_STEP, (uint32_t)step) |
               ckc_field_prep(PMC_PLL_SSR_NSTEP, (uint32_t)nstep) | PMC_PLL_SSR_ENSPREAD;

    return ckc_pll_write_regs(clk->bit, &regs);
}

/* First the outputs go off, then the PLL. */
static int ckc_pll_stop(const struct ckc_clock *clk, struct ckc_pll_regs *regs)
{
    int ret;

    ret = ckc_pll_stop_spread(clk, regs);
    if (ret) {
        return ret;
    }

    regs->ctrl0 &= ~(PMC_PLL_CTRL0_ENPLLCK | PMC_PLL_CTRL0_ENIOPLLCK);
    ret = ckc_pll_write_regs(clk->bit, regs);
    if (ret) {
        return ret;
    }

    regs->ctrl0 &= ~PMC_PLL_CTRL0_ENPLL;

    return ckc_pll_write_regs(clk->bit, regs);
}

/* A PLL starts only with a setting within the limits, and is off again when it does not lock. */
int ckc_pll_clk_set_enable(const struct ckc_clock *clk, bool enable)
{
    struct ckc_pll_regs regs;
    int64_t ref_rate;
    int64_t core;
    int ret;

    ckc_pll_read_regs(clk->bit, &regs);

    if (enable == ((regs.ctrl0 & PMC_PLL_CTRL0_ENPLL) != 0)) {
        return 0;
    }
    if (!enable) {
        return ckc_pll_stop(clk, &regs);
    }

    ref_rate = ckc_clock_get_source_rate(clk, 0);
    core = ckc_pll_calc_reg_rate(ref_rate, &regs, 1);
    if (!core) {
        return -ENODATA;
    }
    ret = ckc_pll_check_setting(clk, ref_rate, ckc_pll_get_ratio(&regs), ckc_pll_get_div(&regs));
    if (ret) {
        return ret;
    }

    ckc_pll_limit_io(&regs, core);
    regs.ctrl0 |= PMC_PLL_CTRL0_ENLOCK | PMC_PLL_CTRL0_ENPLL | PMC_PLL_CTRL0_ENPLLCK;
    ret = ckc_pll_write_regs(clk->bit, &regs);
    if (ret) {
        return ret;
    }

    ret = ckc_pll_wait_lock(clk->bit);
    if (ret) {
        ckc_pll_stop(clk, &regs);
    }

    return ret;
}

bool ckc_pll_clk_get_enable(const struct ckc_clock *clk)
{
    struct ckc_pll_regs regs;

    ckc_pll_read_regs(clk->bit, &regs);

    return (regs.ctrl0 & PMC_PLL_CTRL0_ENPLL) != 0;
}

/* Output to the pin */

void ckc_pll_get_io(const struct ckc_clock *clk, uint32_t *div, bool *enable)
{
    struct ckc_pll_regs regs;

    ckc_pll_read_regs(clk->bit, &regs);
    *div = ckc_field_get(PMC_PLL_CTRL0_DIVIO, regs.ctrl0) + 1;
    *enable = ckc_pll_io_is_on(&regs);
}

int ckc_pll_set_io(const struct ckc_clock *clk, uint32_t div, bool enable)
{
    struct ckc_pll_regs regs;

    ckc_pll_read_regs(clk->bit, &regs);
    regs.ctrl0 &= ~(PMC_PLL_CTRL0_DIVIO | PMC_PLL_CTRL0_ENIOPLLCK);
    regs.ctrl0 |= ckc_field_prep(PMC_PLL_CTRL0_DIVIO, div - 1);
    if (enable) {
        regs.ctrl0 |= PMC_PLL_CTRL0_ENIOPLLCK;
    }

    return ckc_pll_write_regs(clk->bit, &regs);
}
