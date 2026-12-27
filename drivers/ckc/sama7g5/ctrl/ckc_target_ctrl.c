// SPDX-License-Identifier: BSD-3-Clause
/* SAMA7G5 clocks that select a source, divide it or both. */

#include "ckc_target_ctrl.h"
#include "ckc_core.h"
#include "ckc_mmio.h"
#include "ckc_reg.h"
#include "ckc_target.h"
#include "ckc_target_offset.h"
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

static bool ckc_div_is_in(const uint8_t *table, uint32_t len, uint32_t div)
{
    uint32_t i;

    for (i = 0; i < len; i++) {
        if (table[i] == div) {
            return true;
        }
    }

    return false;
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

void ckc_ctrl_read(const struct ckc_clock *clk, struct ckc_ctrl *ctrl)
{
    uint32_t reg;

    ctrl->sel = 0;
    ctrl->en = true;

    switch (clk->type) {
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

int64_t ckc_ctrl_get_source_rate(const struct ckc_clock *clk, uint32_t sel)
{
    enum ckc_node_id parent_id = ckc_clock_get_parent(clk, sel);
    const struct ckc_clock *parent = ckc_clock_get(parent_id);
    bool enable;
    int64_t rate;

    if (!parent) {
        return 0;
    }
    if (clk->type == CKC_CLK_TYPE_PLL_IO) {
        return ckc_pll_get_core_rate(clk);
    }
    if (ckc_target_get_enable(parent_id, &enable) || !enable ||
        ckc_target_get_rate(parent_id, &rate)) {
        return 0;
    }

    return rate;
}

/*
 * Some generic clocks may reach a third of MCK1. While MCK1 is off, its highest rate counts: the
 * peripheral cannot work until MCK1 runs.
 */
static int64_t ckc_gclk_get_max_rate(const struct ckc_clock *clk)
{
    int64_t rate;
    bool enable;

    if (clk->sfr_type == CKC_GCLK_MAX_NONE) {
        return INT64_MAX;
    }
    if (clk->sfr_type != CKC_GCLK_MAX_MCK1_3) {
        return CKC_MHZ(clk->sfr_type);
    }
    if (ckc_target_get_enable(CKC_MCK1, &enable) || !enable ||
        ckc_target_get_rate(CKC_MCK1, &rate) || !rate) {
        rate = CKC_MCK1_MAX;
    }

    return rate / 3;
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

bool ckc_ctrl_has_div(const struct ckc_clock *clk, uint32_t div)
{
    switch (clk->type) {
    case CKC_CLK_TYPE_FCLK:
    case CKC_CLK_TYPE_MCK:
        return ckc_div_is_in(ckc_pres_div, sizeof(ckc_pres_div), div);
    case CKC_CLK_TYPE_MDIV:
        return ckc_div_is_in(ckc_mdiv_div, sizeof(ckc_mdiv_div), div);
    default:
        return div && div <= CKC_LINEAR_DIV_MAX;
    }
}

uint32_t ckc_ctrl_get_max_div(const struct ckc_clock *clk)
{
    switch (clk->type) {
    case CKC_CLK_TYPE_FCLK:
    case CKC_CLK_TYPE_MCK:
        return CKC_PRES_DIV_MAX;
    case CKC_CLK_TYPE_MDIV:
        return CKC_MDIV_DIV_MAX;
    default:
        return CKC_LINEAR_DIV_MAX;
    }
}

/* Smallest divisor that brings src_rate down to rate, or 0 */
static uint32_t ckc_ctrl_find_div(const struct ckc_clock *clk, int64_t src_rate, int64_t rate)
{
    int64_t div = rate < src_rate ? src_rate / (rate + 1) + 1 : 1;

    for (; div <= CKC_LINEAR_DIV_MAX; div++) {
        if (ckc_ctrl_has_div(clk, (uint32_t)div)) {
            return (uint32_t)div;
        }
    }

    return 0;
}

/*
 * Between sources that give the same rate, the current one stays, then the lowest select value is
 * taken.
 */
int ckc_ctrl_find_rate(const struct ckc_clock *clk, int64_t rate, uint32_t flags,
                       struct ckc_ctrl_choice *choice)
{
    int64_t max_rate = ckc_ctrl_get_max_rate(clk);
    bool has_source = false;
    struct ckc_ctrl_choice cur;
    struct ckc_ctrl ctrl;
    bool fixed = flags & CKC_RATE_F_FIXED;

    if (rate <= 0) {
        return -EPERM;
    }
    rate = rate < max_rate ? rate : max_rate;

    ckc_ctrl_read(clk, &ctrl);
    choice->rate = 0;

    for (cur.sel = 0; cur.sel < clk->num_parents; cur.sel++) {
        if (fixed && cur.sel != CKC_RATE_F_GET_SRC_CLK(flags)) {
            continue;
        }
        cur.src_rate = ckc_ctrl_get_source_rate(clk, cur.sel);
        if (!cur.src_rate) {
            continue;
        }
        has_source = true;

        cur.div = ckc_ctrl_find_div(clk, cur.src_rate, rate);
        if (!cur.div) {
            continue;
        }
        cur.rate = cur.src_rate / cur.div;
        if (cur.rate > choice->rate || (cur.rate == choice->rate && cur.sel == ctrl.sel)) {
            *choice = cur;
        }
    }

    if (!has_source) {
        return fixed ? -ENODEV : -ESRCH;
    }

    return choice->rate ? 0 : -EPERM;
}

/*
 * A divisor that grows is written before the source select, and one that shrinks after it: the
 * clock never runs faster than both the old and the new rate.
 */
static int ckc_mck_set(const struct ckc_clock *clk, const struct ckc_ctrl *old, uint32_t sel,
                       uint32_t div)
{
    uint32_t css = ckc_field_prep(PMC_MCR_CSS, sel);
    uint32_t pres = ckc_field_prep(PMC_MCR_DIV, ckc_div_encode(ckc_pres_div, div));
    bool div_first = !old->div || div > old->div;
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
static int ckc_fclk_set(const struct ckc_clock *clk, const struct ckc_ctrl *old, uint32_t sel,
                        uint32_t div)
{
    const struct ckc_clock *mck0 = ckc_clock_get(CKC_MCK0);
    uint32_t pres = ckc_div_encode(ckc_pres_div, div);
    int64_t old_src = ckc_ctrl_get_source_rate(clk, old->sel);
    int64_t new_src = ckc_ctrl_get_source_rate(clk, sel);
    int64_t old_rate = old_src / (old->div ? old->div : 1);
    int64_t new_rate = new_src / div;
    bool faster = new_rate > old_rate;
    int64_t peak = faster ? old_src / div : new_src / (old->div ? old->div : 1);
    struct ckc_ctrl mdiv;
    uint32_t safe_div;
    uint32_t end_div;
    int ret;

    peak = peak > old_rate ? peak : old_rate;
    peak = peak > new_rate ? peak : new_rate;

    ckc_ctrl_read(mck0, &mdiv);
    safe_div = ckc_ctrl_find_div(mck0, peak, CKC_MCK0_MAX);
    end_div = ckc_ctrl_find_div(mck0, new_rate, CKC_MCK0_MAX);
    end_div = end_div > mdiv.div ? end_div : mdiv.div;

    ret = safe_div > mdiv.div ? ckc_cpu_set_mdiv(safe_div) : 0;
    if (!ret) {
        ret = faster ? ckc_cpu_set_field(PMC_CPU_CKR_PRES, pres)
                     : ckc_cpu_set_field(PMC_CPU_CKR_CSS, sel);
    }
    if (!ret) {
        ret = faster ? ckc_cpu_set_field(PMC_CPU_CKR_CSS, sel)
                     : ckc_cpu_set_field(PMC_CPU_CKR_PRES, pres);
    }

    return ret ? ret : ckc_cpu_set_mdiv(end_div);
}

static int ckc_pck_set_enable(const struct ckc_clock *clk, bool enable)
{
    int ret;

    ret = ckc_mmio_write32(ckc_pmc_addr(enable ? PMC_SCER : PMC_SCDR), PMC_SCSR_PCK(clk->bit), 0);

    return ret || !enable ? ret : ckc_pmc_wait_status(PMC_SR_PCKRDY(clk->bit));
}

static int ckc_gclk_set_enable(const struct ckc_clock *clk, bool enable)
{
    int ret;

    ret = ckc_indexed_modify(clk, enable ? 0 : PMC_PCR_GCLKEN, enable ? PMC_PCR_GCLKEN : 0);

    return ret || !enable ? ret : ckc_pmc_wait_status(PMC_SR_GCLKRDY);
}

/* Neither a clock output nor a generic clock switches without glitches: off for the change. */
static int ckc_gated_set(const struct ckc_clock *clk, const struct ckc_ctrl *old, uint32_t sel,
                         uint32_t div)
{
    int ret = 0;

    if (old->en) {
        ret = ckc_ctrl_set_enable(clk, false);
    }
    if (ret) {
        return ret;
    }

    if (clk->type == CKC_CLK_TYPE_PCK) {
        ret = ckc_reg_modify(ckc_clock_get_addr(clk), PMC_PCK_CSS | PMC_PCK_PRES,
                             ckc_field_prep(PMC_PCK_CSS, sel) |
                                 ckc_field_prep(PMC_PCK_PRES, div - 1));
    } else {
        ret = ckc_indexed_modify(clk, PMC_PCR_GCLKCSS | PMC_PCR_GCLKDIV,
                                 ckc_field_prep(PMC_PCR_GCLKCSS, sel) |
                                     ckc_field_prep(PMC_PCR_GCLKDIV, div - 1));
    }

    return ret || !old->en ? ret : ckc_ctrl_set_enable(clk, true);
}

int ckc_ctrl_set(const struct ckc_clock *clk, uint32_t sel, uint32_t div)
{
    int64_t src_rate = ckc_ctrl_get_source_rate(clk, sel);
    struct ckc_ctrl old;

    if (src_rate / div > ckc_ctrl_get_max_rate(clk)) {
        return -EPERM;
    }

    ckc_ctrl_read(clk, &old);
    if (old.sel == sel && old.div == div) {
        return 0;
    }
    if (old.sel != sel && !src_rate) {
        return -ENODEV;
    }

    switch (clk->type) {
    case CKC_CLK_TYPE_PLL_IO:
        return ckc_pll_set_io(clk, div, old.en);
    case CKC_CLK_TYPE_FCLK:
        return ckc_fclk_set(clk, &old, sel, div);
    case CKC_CLK_TYPE_MDIV:
        return ckc_cpu_set_mdiv(div);
    case CKC_CLK_TYPE_MCK:
        return ckc_mck_set(clk, &old, sel, div);
    default:
        return ckc_gated_set(clk, &old, sel, div);
    }
}

/* The source may have changed since the clock was set, so its limit is checked again. */
int ckc_ctrl_set_enable(const struct ckc_clock *clk, bool enable)
{
    struct ckc_ctrl ctrl;
    int ret;

    if (clk->type == CKC_CLK_TYPE_FCLK || clk->type == CKC_CLK_TYPE_MDIV) {
        return -ENOENT;
    }

    ckc_ctrl_read(clk, &ctrl);
    if (enable == ctrl.en) {
        return 0;
    }
    if (enable && (!ctrl.div || ckc_ctrl_get_source_rate(clk, ctrl.sel) / ctrl.div >
                                    ckc_ctrl_get_max_rate(clk))) {
        return -EPERM;
    }

    switch (clk->type) {
    case CKC_CLK_TYPE_PLL_IO:
        return ckc_pll_set_io(clk, enable ? ctrl.div : 1, enable);
    case CKC_CLK_TYPE_MCK:
        ret = ckc_indexed_modify(clk, enable ? 0 : PMC_MCR_EN, enable ? PMC_MCR_EN : 0);
        return ret || !enable ? ret : ckc_pmc_wait_status(PMC_SR_MCKXRDY);
    case CKC_CLK_TYPE_PCK:
        return ckc_pck_set_enable(clk, enable);
    default:
        return ckc_gclk_set_enable(clk, enable);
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
