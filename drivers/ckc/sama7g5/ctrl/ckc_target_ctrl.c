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
static const uint8_t ckc_pres_div[] = { 1U, 2U, 4U, 8U, 16U, 32U, 64U, 3U };
static const uint8_t ckc_mdiv_div[] = { 1U, 2U, 4U, 3U, 5U };

static uint32_t ckc_div_decode(const uint8_t *table, uint32_t len, uint32_t val)
{
    return (val < len) ? table[val] : 0U;
}

/* The divisor is known to be in the table. */
static uint32_t ckc_div_encode(const uint8_t *table, uint32_t div)
{
    uint32_t val = 0U;

    while (table[val] != div) {
        val++;
    }

    return val;
}

/* Smallest divisor of the table that is not below div */
static uint32_t ckc_div_round(const uint8_t *table, uint32_t len, uint32_t div)
{
    uint32_t best = 0U;
    uint32_t i;

    for (i = 0U; i < len; i++) {
        if ((table[i] >= div) && ((best == 0U) || (table[i] < best))) {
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
    (void)ckc_mmio_write32(ckc_clock_get_addr(clk), clk->bit, 0U);
    val = ckc_mmio_read32(ckc_clock_get_addr(clk));
    ckc_unlock();

    return val;
}

static int ckc_indexed_modify(const struct ckc_clock *clk, uint32_t clear, uint32_t set)
{
    uintptr_t addr = ckc_clock_get_addr(clk);
    bool is_mck = (ckc_clock_get_type(clk) == CKC_CLK_TYPE_MCK);
    uint32_t index = is_mck ? PMC_MCR_ID : PMC_PCR_PID;
    uint32_t cmd = is_mck ? PMC_MCR_CMD : PMC_PCR_CMD;
    uint32_t val;
    int ret;

    ckc_lock();
    (void)ckc_mmio_write32(addr, clk->bit, 0U);
    val = (ckc_mmio_read32(addr) & ~(clear | index)) | set | clk->bit;
    ret = ckc_mmio_write32(addr, val | cmd, 0U);
#ifdef CONFIG_MMIO_READBACK
    (void)ckc_mmio_write32(addr, clk->bit, 0U);
    if (((ckc_mmio_read32(addr) ^ val) & (clear | set)) != 0U) {
        ret = -EIO;
    }
#endif
    ckc_unlock();

    return ret;
}

static int ckc_indexed_switch(const struct ckc_clock *clk, uint32_t mask, bool enable)
{
    return ckc_indexed_modify(clk, enable ? 0U : mask, enable ? mask : 0U);
}

bool ckc_clock_is_ctrl(const struct ckc_clock *clk)
{
    bool is_ctrl;

    switch (ckc_clock_get_type(clk)) {
    case CKC_CLK_TYPE_OSC_MUX:
    case CKC_CLK_TYPE_PLL_IO:
    case CKC_CLK_TYPE_FCLK:
    case CKC_CLK_TYPE_MDIV:
    case CKC_CLK_TYPE_MCK:
    case CKC_CLK_TYPE_PCK:
    case CKC_CLK_TYPE_GCLK:
        is_ctrl = true;
        break;
    default:
        is_ctrl = false;
        break;
    }

    return is_ctrl;
}

bool ckc_ctrl_has_divider(const struct ckc_clock *clk)
{
    return ckc_clock_get_type(clk) != CKC_CLK_TYPE_OSC_MUX;
}

bool ckc_ctrl_has_switch(const struct ckc_clock *clk)
{
    enum ckc_clk_type type = ckc_clock_get_type(clk);

    return (type != CKC_CLK_TYPE_OSC_MUX) && (type != CKC_CLK_TYPE_FCLK) &&
           (type != CKC_CLK_TYPE_MDIV);
}

void ckc_ctrl_read(const struct ckc_clock *clk, struct ckc_ctrl *ctrl)
{
    uint32_t reg;

    ctrl->sel = 0U;
    ctrl->div = 1U;
    ctrl->en = true;

    switch (ckc_clock_get_type(clk)) {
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
        ctrl->en = (reg & PMC_MCR_EN) != 0U;
        break;
    case CKC_CLK_TYPE_PCK:
        reg = ckc_mmio_read32(ckc_clock_get_addr(clk));
        ctrl->sel = ckc_field_get(PMC_PCK_CSS, reg);
        ctrl->div = ckc_field_get(PMC_PCK_PRES, reg) + 1U;
        ctrl->en = (ckc_mmio_read32(ckc_pmc_addr(PMC_SCSR)) & PMC_SCSR_PCK(clk->bit)) != 0U;
        break;
    default:
        reg = ckc_indexed_read(clk);
        ctrl->sel = ckc_field_get(PMC_PCR_GCLKCSS, reg);
        ctrl->div = ckc_field_get(PMC_PCR_GCLKDIV, reg) + 1U;
        ctrl->en = (reg & PMC_PCR_GCLKEN) != 0U;
        break;
    }
}

/* The pin output has a divider of its own behind the core. */
int64_t ckc_ctrl_get_pll_rate(const struct ckc_clock *clk, const struct ckc_clock *pll)
{
    return (ckc_clock_get_type(clk) == CKC_CLK_TYPE_PLL_IO) ? ckc_pll_get_core_rate(pll)
                                                            : ckc_pll_clk_get_rate(pll);
}

/*
 * Some generic clocks may reach a third of MCK1. While MCK1 is off, its highest rate counts: the
 * peripheral cannot work until MCK1 runs.
 */
static int64_t ckc_gclk_get_max_rate(const struct ckc_clock *clk)
{
    int64_t mck1_rate;
    int64_t rate;

    if (clk->sfr_type == CKC_GCLK_MAX_NONE) {
        rate = INT64_MAX;
    } else if (clk->sfr_type != CKC_GCLK_MAX_MCK1_3) {
        rate = (int64_t)clk->sfr_type * 1000000;
    } else {
        mck1_rate = ckc_clock_get_rate_for(ckc_clock_get(CKC_MCK1), clk);
        rate = ((mck1_rate != 0) ? mck1_rate : CKC_MCK1_MAX) / 3;
    }

    return rate;
}

static int64_t ckc_mck_get_max_rate(const struct ckc_clock *clk)
{
    int64_t rate = CKC_MCK4_MAX;

    if (clk == ckc_clock_get(CKC_MCK1)) {
        rate = CKC_MCK1_MAX;
    } else if (clk == ckc_clock_get(CKC_MCK3)) {
        rate = CKC_MCK3_MAX;
    } else {
        /* MCK4, or MCK2 with the limit of its PLL */
    }

    return rate;
}

int64_t ckc_ctrl_get_max_rate(const struct ckc_clock *clk)
{
    int64_t rate;

    switch (ckc_clock_get_type(clk)) {
    case CKC_CLK_TYPE_PLL_IO:
        rate = CKC_PLL_IO_MAX;
        break;
    case CKC_CLK_TYPE_FCLK:
        rate = CKC_FCLK_MAX;
        break;
    case CKC_CLK_TYPE_MDIV:
        rate = CKC_MCK0_MAX;
        break;
    case CKC_CLK_TYPE_MCK:
        rate = ckc_mck_get_max_rate(clk);
        break;
    case CKC_CLK_TYPE_GCLK:
        rate = ckc_gclk_get_max_rate(clk);
        break;
    default:
        rate = INT64_MAX;
        break;
    }

    return rate;
}

uint32_t ckc_ctrl_get_max_div(const struct ckc_clock *clk)
{
    uint32_t div;

    switch (ckc_clock_get_type(clk)) {
    case CKC_CLK_TYPE_OSC_MUX:
        div = 1U;
        break;
    case CKC_CLK_TYPE_FCLK:
    case CKC_CLK_TYPE_MCK:
        div = CKC_PRES_DIV_MAX;
        break;
    case CKC_CLK_TYPE_MDIV:
        div = CKC_MDIV_DIV_MAX;
        break;
    default:
        div = CKC_LINEAR_DIV_MAX;
        break;
    }

    return div;
}

uint32_t ckc_ctrl_round_div(const struct ckc_clock *clk, uint32_t div)
{
    uint32_t rounded;

    switch (ckc_clock_get_type(clk)) {
    case CKC_CLK_TYPE_FCLK:
    case CKC_CLK_TYPE_MCK:
        rounded = ckc_div_round(ckc_pres_div, sizeof(ckc_pres_div), div);
        break;
    case CKC_CLK_TYPE_MDIV:
        rounded = ckc_div_round(ckc_mdiv_div, sizeof(ckc_mdiv_div), div);
        break;
    default:
        rounded = div;
        break;
    }

    return rounded;
}

static int ckc_mck_set_field(const struct ckc_clock *clk, bool running, uint32_t mask, uint32_t val)
{
    int ret;

    ret = ckc_indexed_modify(clk, mask, val);

    return ((ret != 0) || !running) ? ret : ckc_pmc_wait_status(PMC_SR_MCKXRDY);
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
    bool div_first = (old->div == 0U) || (choice->div > old->div);
    int ret;

    ret = div_first ? ckc_mck_set_field(clk, old->en, PMC_MCR_DIV, pres)
                    : ckc_mck_set_field(clk, old->en, PMC_MCR_CSS, css);
    if (ret == 0) {
        ret = div_first ? ckc_mck_set_field(clk, old->en, PMC_MCR_CSS, css)
                        : ckc_mck_set_field(clk, old->en, PMC_MCR_DIV, pres);
    }

    return ret;
}

/* One field of PMC_CPU_CKR; the next one may only change when the clock is ready again. */
static int ckc_cpu_set_field(uint32_t mask, uint32_t val)
{
    uintptr_t addr = ckc_pmc_addr(PMC_CPU_CKR);
    int ret = 0;

    if (ckc_field_get(mask, ckc_mmio_read32(addr)) != val) {
        ret = ckc_reg_set_field(addr, mask, val, 0U);
        if (ret == 0) {
            ret = ckc_pmc_wait_status(PMC_SR_MCKRDY);
        }
    }

    return ret;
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
    uint32_t old_div = (old->div != 0U) ? old->div : 1U;
    int64_t old_src = ckc_clock_get_source_rate(clk, old->sel);
    int64_t old_rate = old_src / (int64_t)old_div;
    bool faster = (choice->rate > old_rate);
    int64_t peak = faster ? (old_src / (int64_t)choice->div)
                          : (choice->src_rate / (int64_t)old_div);
    struct ckc_ctrl mdiv;
    uint32_t safe_div;
    uint32_t end_div;
    int ret;

    peak = (peak > old_rate) ? peak : old_rate;
    peak = (peak > choice->rate) ? peak : choice->rate;

    ckc_ctrl_read(mck0, &mdiv);
    safe_div = ckc_ctrl_find_div(mck0, peak, CKC_MCK0_MAX);
    end_div = ckc_ctrl_find_div(mck0, choice->rate, CKC_MCK0_MAX);
    end_div = (end_div > mdiv.div) ? end_div : mdiv.div;

    ret = (safe_div > mdiv.div) ? ckc_cpu_set_mdiv(safe_div) : 0;
    if (ret == 0) {
        ret = faster ? ckc_cpu_set_field(PMC_CPU_CKR_PRES, pres)
                     : ckc_cpu_set_field(PMC_CPU_CKR_CSS, choice->sel);
    }
    if (ret == 0) {
        ret = faster ? ckc_cpu_set_field(PMC_CPU_CKR_CSS, choice->sel)
                     : ckc_cpu_set_field(PMC_CPU_CKR_PRES, pres);
    }

    return (ret != 0) ? ret : ckc_cpu_set_mdiv(end_div);
}

/* The status bits tell nothing about a clock that goes off, and the pin of a PLL has none. */
int ckc_ctrl_set_enable(const struct ckc_clock *clk, const struct ckc_ctrl *old, bool enable)
{
    uint32_t ready;
    int ret;

    switch (ckc_clock_get_type(clk)) {
    case CKC_CLK_TYPE_PLL_IO:
        ready = 0U;
        ret = ckc_pll_set_io(clk, enable ? old->div : 1U, enable);
        break;
    case CKC_CLK_TYPE_PCK:
        ready = PMC_SR_PCKRDY(clk->bit);
        ret = ckc_mmio_write32(ckc_pmc_addr(enable ? PMC_SCER : PMC_SCDR), PMC_SCSR_PCK(clk->bit),
                               0U);
        break;
    case CKC_CLK_TYPE_MCK:
        ready = PMC_SR_MCKXRDY;
        ret = ckc_indexed_switch(clk, PMC_MCR_EN, enable);
        break;
    default:
        ready = PMC_SR_GCLKRDY;
        ret = ckc_indexed_switch(clk, PMC_PCR_GCLKEN, enable);
        break;
    }

    return ((ret != 0) || !enable) ? ret : ckc_pmc_wait_status(ready);
}

static int ckc_gated_write(const struct ckc_clock *clk, const struct ckc_ctrl_choice *choice)
{
    int ret;

    if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_PCK) {
        ret = ckc_reg_modify(ckc_clock_get_addr(clk), PMC_PCK_CSS | PMC_PCK_PRES,
                             ckc_field_prep(PMC_PCK_CSS, choice->sel) |
                                 ckc_field_prep(PMC_PCK_PRES, choice->div - 1U));
    } else {
        ret = ckc_indexed_modify(clk, PMC_PCR_GCLKCSS | PMC_PCR_GCLKDIV,
                                 ckc_field_prep(PMC_PCR_GCLKCSS, choice->sel) |
                                     ckc_field_prep(PMC_PCR_GCLKDIV, choice->div - 1U));
    }

    return ret;
}

/* Neither a clock output nor a generic clock switches without glitches: off for the change. */
static int ckc_gated_set(const struct ckc_clock *clk, const struct ckc_ctrl *old,
                         const struct ckc_ctrl_choice *choice)
{
    int ret;

    ret = old->en ? ckc_ctrl_set_enable(clk, old, false) : 0;
    if (ret == 0) {
        ret = ckc_gated_write(clk, choice);
    }

    return ((ret != 0) || !old->en) ? ret : ckc_ctrl_set_enable(clk, old, true);
}

int ckc_ctrl_set(const struct ckc_clock *clk, const struct ckc_ctrl *old,
                 const struct ckc_ctrl_choice *choice)
{
    int ret;

    switch (ckc_clock_get_type(clk)) {
    case CKC_CLK_TYPE_OSC_MUX:
        ret = ckc_osc_set_select(clk, choice->sel);
        break;
    case CKC_CLK_TYPE_PLL_IO:
        ret = ckc_pll_set_io(clk, choice->div, old->en);
        break;
    case CKC_CLK_TYPE_FCLK:
        ret = ckc_fclk_set(clk, old, choice);
        break;
    case CKC_CLK_TYPE_MDIV:
        ret = ckc_cpu_set_mdiv(choice->div);
        break;
    case CKC_CLK_TYPE_MCK:
        ret = ckc_mck_set(clk, old, choice);
        break;
    default:
        ret = ckc_gated_set(clk, old, choice);
        break;
    }

    return ret;
}

int ckc_periph_set_enable(const struct ckc_clock *clk, bool enable)
{
    return ckc_indexed_switch(clk, PMC_PCR_EN, enable);
}

bool ckc_periph_get_enable(const struct ckc_clock *clk)
{
    return (ckc_indexed_read(clk) & PMC_PCR_EN) != 0U;
}
