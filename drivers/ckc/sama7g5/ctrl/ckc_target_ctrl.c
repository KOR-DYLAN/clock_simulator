// SPDX-License-Identifier: BSD-3-Clause
/* SAMA7G5 clocks that select a source, divide it or both. */

#include "ckc_ctrl.h"
#include "ckc_core.h"
#include "ckc_mmio.h"
#include "ckc_pll.h"
#include "ckc_reg.h"
#include "ckc_target_offset.h"
#include "ckc_target_osc.h"
#include "ckc_target_pll.h"
#include "ckc_target_pll_spec.h"

/* Highest rates in Hz. MCK2 follows its PLL, which has the same limit. */
#define CKC_FCLK_MAX 1000000000
#define CKC_MCK0_MAX 200000000
#define CKC_MCK1_MAX 200000000
#define CKC_MCK3_MAX 266000000
#define CKC_MCK4_MAX 400000000

#define CKC_PRES_DIV_MAX   64U
#define CKC_MDIV_DIV_MAX   5U
#define CKC_LINEAR_DIV_MAX 256U

/* Divisors by register value: PRES of PMC_CPU_CKR and DIV of PMC_MCR; MDIV of PMC_CPU_CKR */
static const uint8_t ckc_pres_div[] = { 1, 2, 4, 8, 16, 32, 64, 3 };
static const uint8_t ckc_mdiv_div[] = { 1, 2, 4, 3, 5 };

static uint32_t ckc_div_decode(const uint8_t *table, uint32_t len, uint32_t val)
{
    return val < len ? table[val] : 0;
}

/* The divisor is known to be in the table. */
static uint32_t ckc_div_encode(const uint8_t *table, uint32_t div)
{
    uint32_t val = 0;

    while (table[val] != div) {
        val++;
    }

    return val;
}

/* Smallest divisor of the table that is not below div */
static uint32_t ckc_div_round(const uint8_t *table, uint32_t len, uint32_t div)
{
    uint32_t best = 0;
    uint32_t i;

    for (i = 0; i < len; i++) {
        if (table[i] >= div && (!best || table[i] < best)) {
            best = table[i];
        }
    }

    return best;
}

static uintptr_t ckc_pmc_addr(uint32_t offset)
{
    return ckc_mmio_get_base(PMC__SFR) + offset;
}

static int ckc_pmc_wait_status(uint32_t mask)
{
    return ckc_mmio_poll32(ckc_pmc_addr(PMC_SR), mask, mask);
}

/*
 * PMC_MCR and PMC_PCR hold the setting of one of several clocks. A write without the command bit
 * selects the clock to be read; one with it changes the clock.
 */
static uint32_t ckc_indexed_read(const struct ckc_clock *clk)
{
    uint32_t val;

    ckc_lock();
    ckc_mmio_write32(ckc_clock_get_addr(clk), clk->bit, 0);
    val = ckc_mmio_read32(ckc_clock_get_addr(clk));
    ckc_unlock();

    return val;
}

static int ckc_indexed_modify(const struct ckc_clock *clk, uint32_t clear, uint32_t set)
{
    uintptr_t addr = ckc_clock_get_addr(clk);
    uint32_t index = clk->type == CKC_CLK_TYPE_MCK ? PMC_MCR_ID : PMC_PCR_PID;
    uint32_t cmd = clk->type == CKC_CLK_TYPE_MCK ? PMC_MCR_CMD : PMC_PCR_CMD;
    uint32_t val;
    int ret;

    ckc_lock();
    ckc_mmio_write32(addr, clk->bit, 0);
    val = (ckc_mmio_read32(addr) & ~(clear | index)) | set | clk->bit;
    ret = ckc_mmio_write32(addr, val | cmd, 0);
#ifdef CONFIG_MMIO_READBACK
    ckc_mmio_write32(addr, clk->bit, 0);
    if ((ckc_mmio_read32(addr) ^ val) & (clear | set)) {
        ret = -EIO;
    }
#endif
    ckc_unlock();

    return ret;
}

bool ckc_clock_is_ctrl(const struct ckc_clock *clk)
{
    switch (clk->type) {
    case CKC_CLK_TYPE_OSC_MUX:
    case CKC_CLK_TYPE_PLL_IO:
    case CKC_CLK_TYPE_FCLK:
    case CKC_CLK_TYPE_MDIV:
    case CKC_CLK_TYPE_MCK:
    case CKC_CLK_TYPE_PCK:
    case CKC_CLK_TYPE_GCLK:
        return true;
    default:
        return false;
    }
}

bool ckc_ctrl_has_divider(const struct ckc_clock *clk)
{
    return clk->type != CKC_CLK_TYPE_OSC_MUX;
}

bool ckc_ctrl_has_switch(const struct ckc_clock *clk)
{
    return clk->type != CKC_CLK_TYPE_OSC_MUX && clk->type != CKC_CLK_TYPE_FCLK &&
           clk->type != CKC_CLK_TYPE_MDIV;
}

void ckc_ctrl_read(const struct ckc_clock *clk, struct ckc_ctrl *ctrl)
{
    uint32_t reg;

    ctrl->sel = 0;
    ctrl->div = 1;
    ctrl->en = true;

    switch (clk->type) {
    case CKC_CLK_TYPE_OSC_MUX:
        ctrl->sel = ckc_osc_get_select(clk);
        ctrl->en = ckc_osc_get_enable(ckc_clock_get(ckc_clock_get_parent(clk, ctrl->sel)));
        break;
    case CKC_CLK_TYPE_PLL_IO:
        ckc_pll_get_io(clk, &ctrl->div, &ctrl->en);
        break;
    case CKC_CLK_TYPE_FCLK:
        reg = ckc_mmio_read32(ckc_clock_get_addr(clk));
        ctrl->sel = ckc_field_get(PMC_CPU_CKR_CSS, reg);
        ctrl->div = ckc_div_decode(ckc_pres_div, sizeof(ckc_pres_div),
                                   ckc_field_get(PMC_CPU_CKR_PRES, reg));
        break;
    case CKC_CLK_TYPE_MDIV:
        reg = ckc_mmio_read32(ckc_clock_get_addr(clk));
        ctrl->div = ckc_div_decode(ckc_mdiv_div, sizeof(ckc_mdiv_div),
                                   ckc_field_get(PMC_CPU_CKR_MDIV, reg));
        break;
    case CKC_CLK_TYPE_MCK:
        reg = ckc_indexed_read(clk);
        ctrl->sel = ckc_field_get(PMC_MCR_CSS, reg);
        ctrl->div =
            ckc_div_decode(ckc_pres_div, sizeof(ckc_pres_div), ckc_field_get(PMC_MCR_DIV, reg));
        ctrl->en = reg & PMC_MCR_EN;
        break;
    case CKC_CLK_TYPE_PCK:
        reg = ckc_mmio_read32(ckc_clock_get_addr(clk));
        ctrl->sel = ckc_field_get(PMC_PCK_CSS, reg);
        ctrl->div = ckc_field_get(PMC_PCK_PRES, reg) + 1;
        ctrl->en = ckc_mmio_read32(ckc_pmc_addr(PMC_SCSR)) & PMC_SCSR_PCK(clk->bit);
        break;
    default:
        reg = ckc_indexed_read(clk);
        ctrl->sel = ckc_field_get(PMC_PCR_GCLKCSS, reg);
        ctrl->div = ckc_field_get(PMC_PCR_GCLKDIV, reg) + 1;
        ctrl->en = reg & PMC_PCR_GCLKEN;
        break;
    }
}

/* The pin output has a divider of its own behind the core. */
int64_t ckc_ctrl_get_pll_rate(const struct ckc_clock *clk, const struct ckc_clock *pll)
{
    return clk->type == CKC_CLK_TYPE_PLL_IO ? ckc_pll_get_core_rate(pll)
                                            : ckc_pll_clk_get_rate(pll);
}

/*
 * Some generic clocks may reach a third of MCK1. While MCK1 is off, its highest rate counts: the
 * peripheral cannot work until MCK1 runs.
 */
static int64_t ckc_gclk_get_max_rate(const struct ckc_clock *clk)
{
    int64_t rate;

    if (clk->sfr_type == CKC_GCLK_MAX_NONE) {
        return INT64_MAX;
    }
    if (clk->sfr_type != CKC_GCLK_MAX_MCK1_3) {
        return CKC_MHZ(clk->sfr_type);
    }
    rate = ckc_clock_get_rate_for(ckc_clock_get(CKC_MCK1), clk);

    return (rate ? rate : CKC_MCK1_MAX) / 3;
}

int64_t ckc_ctrl_get_max_rate(const struct ckc_clock *clk)
{
    switch (clk->type) {
    case CKC_CLK_TYPE_PLL_IO:
        return CKC_PLL_IO_MAX;
    case CKC_CLK_TYPE_FCLK:
        return CKC_FCLK_MAX;
    case CKC_CLK_TYPE_MDIV:
        return CKC_MCK0_MAX;
    case CKC_CLK_TYPE_MCK:
        if (clk == ckc_clock_get(CKC_MCK1)) {
            return CKC_MCK1_MAX;
        }
        return clk == ckc_clock_get(CKC_MCK3) ? CKC_MCK3_MAX : CKC_MCK4_MAX;
    case CKC_CLK_TYPE_GCLK:
        return ckc_gclk_get_max_rate(clk);
    default:
        return INT64_MAX;
    }
}

uint32_t ckc_ctrl_get_max_div(const struct ckc_clock *clk)
{
    switch (clk->type) {
    case CKC_CLK_TYPE_OSC_MUX:
        return 1;
    case CKC_CLK_TYPE_FCLK:
    case CKC_CLK_TYPE_MCK:
        return CKC_PRES_DIV_MAX;
    case CKC_CLK_TYPE_MDIV:
        return CKC_MDIV_DIV_MAX;
    default:
        return CKC_LINEAR_DIV_MAX;
    }
}

uint32_t ckc_ctrl_round_div(const struct ckc_clock *clk, uint32_t div)
{
    switch (clk->type) {
    case CKC_CLK_TYPE_FCLK:
    case CKC_CLK_TYPE_MCK:
        return ckc_div_round(ckc_pres_div, sizeof(ckc_pres_div), div);
    case CKC_CLK_TYPE_MDIV:
        return ckc_div_round(ckc_mdiv_div, sizeof(ckc_mdiv_div), div);
    default:
        return div;
    }
}

/*
 * A divisor that grows is written before the source select, and one that shrinks after it: the
 * clock never runs faster than both the old and the new rate.
 */
static int ckc_mck_set(const struct ckc_clock *clk, const struct ckc_ctrl *old,
                       const struct ckc_ctrl_choice *choice)
{
    uint32_t css = ckc_field_prep(PMC_MCR_CSS, choice->sel);
    uint32_t pres = ckc_field_prep(PMC_MCR_DIV, ckc_div_encode(ckc_pres_div, choice->div));
    bool div_first = !old->div || choice->div > old->div;
    int ret;

    ret = div_first ? ckc_indexed_modify(clk, PMC_MCR_DIV, pres)
                    : ckc_indexed_modify(clk, PMC_MCR_CSS, css);
    if (!ret && old->en) {
        ret = ckc_pmc_wait_status(PMC_SR_MCKXRDY);
    }
    if (ret) {
        return ret;
    }

    ret = div_first ? ckc_indexed_modify(clk, PMC_MCR_CSS, css)
                    : ckc_indexed_modify(clk, PMC_MCR_DIV, pres);

    return ret || !old->en ? ret : ckc_pmc_wait_status(PMC_SR_MCKXRDY);
}

/* One field of PMC_CPU_CKR; the next one may only change when the clock is ready again. */
static int ckc_cpu_set_field(uint32_t mask, uint32_t val)
{
    uintptr_t addr = ckc_pmc_addr(PMC_CPU_CKR);
    int ret;

    if (ckc_field_get(mask, ckc_mmio_read32(addr)) == val) {
        return 0;
    }

    ret = ckc_reg_set_field(addr, mask, val, 0);

    return ret ? ret : ckc_pmc_wait_status(PMC_SR_MCKRDY);
}

static int ckc_cpu_set_mdiv(uint32_t div)
{
    return ckc_cpu_set_field(PMC_CPU_CKR_MDIV, ckc_div_encode(ckc_mdiv_div, div));
}

/*
 * The data sheet wants PRES before CSS for a faster clock, and CSS before PRES for a slower one.
 * The step between them can be faster than both ends: MDIV covers it, so that MCK0 stays within its
 * limit all the time, and takes its final value at the end.
 */
static int ckc_fclk_set(const struct ckc_clock *clk, const struct ckc_ctrl *old,
                        const struct ckc_ctrl_choice *choice)
{
    const struct ckc_clock *mck0 = ckc_clock_get(CKC_MCK0);
    uint32_t pres = ckc_div_encode(ckc_pres_div, choice->div);
    uint32_t old_div = old->div ? old->div : 1;
    int64_t old_src = ckc_clock_get_source_rate(clk, old->sel);
    int64_t old_rate = old_src / old_div;
    bool faster = choice->rate > old_rate;
    int64_t peak = faster ? old_src / choice->div : choice->src_rate / old_div;
    struct ckc_ctrl mdiv;
    uint32_t safe_div;
    uint32_t end_div;
    int ret;

    peak = peak > old_rate ? peak : old_rate;
    peak = peak > choice->rate ? peak : choice->rate;

    ckc_ctrl_read(mck0, &mdiv);
    safe_div = ckc_ctrl_find_div(mck0, peak, CKC_MCK0_MAX);
    end_div = ckc_ctrl_find_div(mck0, choice->rate, CKC_MCK0_MAX);
    end_div = end_div > mdiv.div ? end_div : mdiv.div;

    ret = safe_div > mdiv.div ? ckc_cpu_set_mdiv(safe_div) : 0;
    if (!ret) {
        ret = faster ? ckc_cpu_set_field(PMC_CPU_CKR_PRES, pres)
                     : ckc_cpu_set_field(PMC_CPU_CKR_CSS, choice->sel);
    }
    if (!ret) {
        ret = faster ? ckc_cpu_set_field(PMC_CPU_CKR_CSS, choice->sel)
                     : ckc_cpu_set_field(PMC_CPU_CKR_PRES, pres);
    }

    return ret ? ret : ckc_cpu_set_mdiv(end_div);
}

/* The status bits tell nothing about a clock that goes off. */
int ckc_ctrl_set_enable(const struct ckc_clock *clk, const struct ckc_ctrl *old, bool enable)
{
    uint32_t mask;
    uint32_t ready;
    int ret;

    switch (clk->type) {
    case CKC_CLK_TYPE_PLL_IO:
        return ckc_pll_set_io(clk, enable ? old->div : 1, enable);
    case CKC_CLK_TYPE_PCK:
        ready = PMC_SR_PCKRDY(clk->bit);
        ret = ckc_mmio_write32(ckc_pmc_addr(enable ? PMC_SCER : PMC_SCDR), PMC_SCSR_PCK(clk->bit),
                               0);
        break;
    default:
        mask = clk->type == CKC_CLK_TYPE_MCK ? PMC_MCR_EN : PMC_PCR_GCLKEN;
        ready = clk->type == CKC_CLK_TYPE_MCK ? PMC_SR_MCKXRDY : PMC_SR_GCLKRDY;
        ret = ckc_indexed_modify(clk, enable ? 0 : mask, enable ? mask : 0);
        break;
    }

    return ret || !enable ? ret : ckc_pmc_wait_status(ready);
}

/* Neither a clock output nor a generic clock switches without glitches: off for the change. */
static int ckc_gated_set(const struct ckc_clock *clk, const struct ckc_ctrl *old,
                         const struct ckc_ctrl_choice *choice)
{
    int ret;

    ret = old->en ? ckc_ctrl_set_enable(clk, old, false) : 0;
    if (ret) {
        return ret;
    }

    if (clk->type == CKC_CLK_TYPE_PCK) {
        ret = ckc_reg_modify(ckc_clock_get_addr(clk), PMC_PCK_CSS | PMC_PCK_PRES,
                             ckc_field_prep(PMC_PCK_CSS, choice->sel) |
                                 ckc_field_prep(PMC_PCK_PRES, choice->div - 1));
    } else {
        ret = ckc_indexed_modify(clk, PMC_PCR_GCLKCSS | PMC_PCR_GCLKDIV,
                                 ckc_field_prep(PMC_PCR_GCLKCSS, choice->sel) |
                                     ckc_field_prep(PMC_PCR_GCLKDIV, choice->div - 1));
    }

    return ret || !old->en ? ret : ckc_ctrl_set_enable(clk, old, true);
}

int ckc_ctrl_set(const struct ckc_clock *clk, const struct ckc_ctrl *old,
                 const struct ckc_ctrl_choice *choice)
{
    switch (clk->type) {
    case CKC_CLK_TYPE_OSC_MUX:
        return ckc_osc_set_select(clk, choice->sel);
    case CKC_CLK_TYPE_PLL_IO:
        return ckc_pll_set_io(clk, choice->div, old->en);
    case CKC_CLK_TYPE_FCLK:
        return ckc_fclk_set(clk, old, choice);
    case CKC_CLK_TYPE_MDIV:
        return ckc_cpu_set_mdiv(choice->div);
    case CKC_CLK_TYPE_MCK:
        return ckc_mck_set(clk, old, choice);
    default:
        return ckc_gated_set(clk, old, choice);
    }
}

int ckc_periph_set_enable(const struct ckc_clock *clk, bool enable)
{
    return ckc_indexed_modify(clk, enable ? 0 : PMC_PCR_EN, enable ? PMC_PCR_EN : 0);
}

bool ckc_periph_get_enable(const struct ckc_clock *clk)
{
    return ckc_indexed_read(clk) & PMC_PCR_EN;
}
