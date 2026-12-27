// SPDX-License-Identifier: BSD-3-Clause
/* STM32MP23/25 clocks that select a source, divide it or both, and the peripheral switches. */

#include "ckc_target_ctrl.h"
#include "ckc_core.h"
#include "ckc_mmio.h"
#include "ckc_reg.h"
#include "ckc_target.h"
#include "ckc_target_osc.h"

/* Highest rates in Hz. The RTC needs less than 4 MHz. */
#define CKC_LS_MCU_MAX 200000000
#define CKC_RTC_MAX    3999999

/* Dividers of a channel: 1, 2, 4 or 1024, then 1 to 64 */
#define CKC_FINDIV_MAX  64U
#define CKC_PREDIV_LAST 3U

static const uint16_t ckc_prediv_div[] = { 1, 2, 4, 1024 };

#define CKC_APB_LOG2_MAX 4U
#define CKC_RTC_DIV_MAX  64U

/* Fields of a source select, before the shift */
static const struct ckc_mux_desc {
    uint32_t mask;
    uint32_t enable;
} ckc_mux_descs[] = {
    [CKC_MUX_1BIT] = { GENMASK(0, 0), 0 },
    [CKC_MUX_2BIT] = { GENMASK(1, 0), 0 },
    [CKC_MUX_MCO] = { RCC_MCOCFGR_SEL, RCC_MCOCFGR_ON },
    [CKC_MUX_RTC] = { GENMASK(1, 0), RCC_BDCR_RTCCKEN },
    [CKC_MUX_CPU1] = { SSC_CHGCLKREQ_REQ, 0 },
};

/* Dividers of a channel as an index of ckc_prediv_div[] and a divisor */
struct ckc_channel_div {
    uint32_t pre;
    uint32_t fin;
};

static uintptr_t ckc_rcc_addr(uint32_t offset)
{
    return ckc_mmio_get_base(RCC__SFR) + offset;
}

bool ckc_clock_is_ctrl(const struct ckc_clock *clk)
{
    return clk->type == CKC_CLK_TYPE_CHANNEL || clk->type == CKC_CLK_TYPE_DIV ||
           clk->type == CKC_CLK_TYPE_MUX;
}

/* State */

/* fin is 0 for a reserved value of the first divider. */
static void ckc_channel_read_div(const struct ckc_clock *clk, struct ckc_channel_div *div)
{
    uint32_t pre = ckc_field_get(RCC_PREDIVCFGR_DIV,
                                 ckc_mmio_read32(ckc_rcc_addr(RCC_PREDIV_CFGR(clk->bit))));

    div->fin = ckc_field_get(RCC_FINDIVCFGR_DIV,
                             ckc_mmio_read32(ckc_rcc_addr(RCC_FINDIV_CFGR(clk->bit)))) +
               1;
    for (div->pre = 0; div->pre <= CKC_PREDIV_LAST; div->pre++) {
        if (ckc_prediv_div[div->pre] == pre + 1) {
            return;
        }
    }
    div->pre = 0;
    div->fin = 0;
}

/*
 * The timers run at the bus rate multiplied by 2 or 4, but not above the rate of CKC_ICN_LS_MCU.
 * This is the same as a divisor of that clock.
 */
static uint32_t ckc_timg_calc_div(const struct ckc_clock *clk, uint32_t pre)
{
    enum ckc_node_id apb_id = clk == ckc_clock_get(CKC_KER_TIMG1) ? CKC_ICN_APB1 : CKC_ICN_APB2;
    struct ckc_ctrl apb;

    ckc_ctrl_read(ckc_clock_get(apb_id), &apb);

    return apb.div > (2U << pre) ? apb.div / (2U << pre) : !!apb.div;
}

static uint32_t ckc_div_read(const struct ckc_clock *clk)
{
    uint32_t reg = ckc_mmio_read32(ckc_clock_get_addr(clk));
    uint32_t val;

    switch (clk->sfr_type) {
    case CKC_DIV_LSMCU:
        return (reg & RCC_LSMCUDIVR_DIV) + 1;
    case CKC_DIV_APB:
        val = ckc_field_get(RCC_APBDIVR_DIV, reg);
        return val <= CKC_APB_LOG2_MAX ? 1U << val : 0;
    case CKC_DIV_TIMG:
        return ckc_timg_calc_div(clk, reg & RCC_TIMGPRER_PRE);
    case CKC_DIV_RTC:
        return ckc_field_get(RCC_RTCDIVR_RTCDIV, reg) + 1;
    default:
        return reg & SSC_CHGCLKREQ_DIVSEL ? 1 : 2;
    }
}

void ckc_ctrl_read(const struct ckc_clock *clk, struct ckc_ctrl *ctrl)
{
    const struct ckc_mux_desc *mux;
    struct ckc_channel_div div;
    uint32_t reg;

    ctrl->sel = 0;
    ctrl->div = 1;
    ctrl->en = true;

    switch (clk->type) {
    case CKC_CLK_TYPE_CHANNEL:
        ckc_channel_read_div(clk, &div);
        reg = ckc_mmio_read32(ckc_clock_get_addr(clk));
        ctrl->sel = ckc_field_get(RCC_XBARCFGR_SEL, reg);
        ctrl->div = ckc_prediv_div[div.pre] * div.fin;
        ctrl->en = reg & RCC_XBARCFGR_EN &&
                   ckc_mmio_read32(ckc_rcc_addr(RCC_FINDIV_CFGR(clk->bit))) & RCC_FINDIVCFGR_EN;
        break;
    case CKC_CLK_TYPE_DIV:
        ctrl->div = ckc_div_read(clk);
        break;
    default:
        mux = &ckc_mux_descs[clk->sfr_type];
        reg = ckc_mmio_read32(ckc_clock_get_addr(clk));
        ctrl->sel = reg >> clk->bit & mux->mask;
        ctrl->en = !mux->enable || reg & mux->enable;
        break;
    }
}

/* Rates */

int64_t ckc_ctrl_get_source_rate(const struct ckc_clock *clk, uint32_t sel)
{
    enum ckc_node_id parent_id = ckc_clock_get_parent(clk, sel);
    const struct ckc_clock *parent = ckc_clock_get(parent_id);
    bool enable;
    int64_t rate;

    if (!parent || ckc_target_get_rate(parent_id, &rate)) {
        return 0;
    }

    /* the rate of a PLL already tells whether it runs */
    if (parent->type != CKC_CLK_TYPE_PLL &&
        (ckc_target_get_enable(parent_id, &enable) || !enable)) {
        return 0;
    }

    return rate;
}

int64_t ckc_ctrl_get_max_rate(const struct ckc_clock *clk)
{
    if (clk->type == CKC_CLK_TYPE_CHANNEL) {
        return CKC_MHZ(ckc_channel_max_mhz[clk->bit]);
    }
    if (clk->type == CKC_CLK_TYPE_MUX) {
        return clk->sfr_type == CKC_MUX_CPU1 ? CKC_CPU1_MAX_RATE : INT64_MAX;
    }

    switch (clk->sfr_type) {
    case CKC_DIV_RTC:
        return CKC_RTC_MAX;
    case CKC_DIV_CPU1:
        return CKC_CPU1_MAX_RATE;
    default:
        return CKC_LS_MCU_MAX;
    }
}

/* Divisors */

/* First divider with which the second one reaches at least div; -ERANGE when none does */
static int ckc_channel_find_div(uint32_t div, struct ckc_channel_div *result)
{
    uint32_t step;

    for (result->pre = 0; result->pre <= CKC_PREDIV_LAST; result->pre++) {
        step = ckc_prediv_div[result->pre];
        if (div <= step * CKC_FINDIV_MAX) {
            result->fin = (div + step - 1) / step;
            return 0;
        }
    }

    return -ERANGE;
}

/* Smallest divisor of the hardware that is not below div, or 0 */
static uint32_t ckc_ctrl_round_div(const struct ckc_clock *clk, uint32_t div)
{
    struct ckc_channel_div channel;
    uint32_t max_div = ckc_ctrl_get_max_div(clk);
    uint32_t low;

    if (!div || div > max_div) {
        return 0;
    }
    if (clk->type == CKC_CLK_TYPE_CHANNEL) {
        return ckc_channel_find_div(div, &channel) ? 0 : ckc_prediv_div[channel.pre] * channel.fin;
    }
    if (clk->type != CKC_CLK_TYPE_DIV || clk->sfr_type == CKC_DIV_RTC) {
        return div;
    }
    if (clk->sfr_type == CKC_DIV_TIMG) {
        low = ckc_timg_calc_div(clk, 1);
        return div <= low ? low : max_div;
    }

    for (low = 1; low < div; low *= 2) {
    }

    return low;
}

bool ckc_ctrl_has_div(const struct ckc_clock *clk, uint32_t div)
{
    return div && ckc_ctrl_round_div(clk, div) == div;
}

uint32_t ckc_ctrl_get_max_div(const struct ckc_clock *clk)
{
    if (clk->type == CKC_CLK_TYPE_CHANNEL) {
        return ckc_prediv_div[CKC_PREDIV_LAST] * CKC_FINDIV_MAX;
    }
    if (clk->type != CKC_CLK_TYPE_DIV) {
        return 1;
    }

    switch (clk->sfr_type) {
    case CKC_DIV_APB:
        return 1U << CKC_APB_LOG2_MAX;
    case CKC_DIV_TIMG:
        return ckc_timg_calc_div(clk, 0);
    case CKC_DIV_RTC:
        return CKC_RTC_DIV_MAX;
    default:
        return 2;
    }
}

/* Smallest divisor that brings src_rate down to rate, or 0 */
static uint32_t ckc_ctrl_find_div(const struct ckc_clock *clk, int64_t src_rate, int64_t rate)
{
    int64_t div = rate < src_rate ? src_rate / (rate + 1) + 1 : 1;

    return div <= ckc_ctrl_get_max_div(clk) ? ckc_ctrl_round_div(clk, (uint32_t)div) : 0;
}

/*
 * Between sources that give the same rate, the current one stays, then the lowest select value is
 * taken.
 */
int ckc_ctrl_find_rate(const struct ckc_clock *clk, int64_t rate, uint32_t flags,
                       struct ckc_ctrl_choice *choice)
{
    int64_t max_rate = ckc_ctrl_get_max_rate(clk);
    bool fixed = flags & CKC_RATE_F_FIXED;
    struct ckc_ctrl_choice cur;
    bool has_source = false;
    struct ckc_ctrl ctrl;

    if (rate <= 0) {
        return -EPERM;
    }
    rate = rate < max_rate ? rate : max_rate;

    ckc_ctrl_read(clk, &ctrl);
    *choice = (struct ckc_ctrl_choice){ 0 };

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

/* Changes */

/* Write a divider of a channel; its busy bit is in a register of its own. */
static int ckc_channel_write_div(uint32_t offset, uint32_t mask, uint32_t val, uint32_t status,
                                 uint32_t busy)
{
    int ret;

    ret = ckc_mmio_poll32(ckc_rcc_addr(status), busy, 0);
    ret = ret ? ret : ckc_reg_modify(ckc_rcc_addr(offset), mask, ckc_field_prep(mask, val));

    return ret ? ret : ckc_mmio_poll32(ckc_rcc_addr(status), busy, 0);
}

static int ckc_channel_write_divs(const struct ckc_clock *clk, struct ckc_channel_div *old,
                                  uint32_t pre, uint32_t fin)
{
    uint32_t busy = BIT(clk->bit % 32U);
    int ret = 0;

    if (pre != old->pre) {
        ret = ckc_channel_write_div(RCC_PREDIV_CFGR(clk->bit), RCC_PREDIVCFGR_DIV,
                                    ckc_prediv_div[pre] - 1U, RCC_PREDIV_SR(clk->bit), busy);
    }
    if (!ret && fin != old->fin) {
        ret = ckc_channel_write_div(RCC_FINDIV_CFGR(clk->bit), RCC_FINDIVCFGR_DIV, fin - 1,
                                    RCC_FINDIV_SR(clk->bit), busy);
    }
    old->pre = pre;
    old->fin = fin;

    return ret;
}

/*
 * Dividers that grow are written before the source select, and those that shrink after it: the
 * clock never runs faster than both the old and the new rate.
 */
static int ckc_channel_set(const struct ckc_clock *clk, uint32_t sel, uint32_t div)
{
    struct ckc_channel_div cur;
    struct ckc_channel_div end;
    int ret;

    ret = ckc_channel_find_div(div, &end);
    if (ret) {
        return ret;
    }
    ckc_channel_read_div(clk, &cur);

    ret = ckc_channel_write_divs(clk, &cur, end.pre > cur.pre ? end.pre : cur.pre,
                                 end.fin > cur.fin ? end.fin : cur.fin);
    if (!ret) {
        ret = ckc_reg_set_field(ckc_clock_get_addr(clk), RCC_XBARCFGR_SEL, sel, RCC_XBARCFGR_STS);
    }

    return ret ? ret : ckc_channel_write_divs(clk, &cur, end.pre, end.fin);
}

/* Write a bus divider and wait until it is taken over. */
static int ckc_div_write(const struct ckc_clock *clk, uint32_t mask, uint32_t val)
{
    uintptr_t addr = ckc_clock_get_addr(clk);
    int ret;

    ret = ckc_reg_modify(addr, mask, ckc_field_prep(mask, val));

    return ret ? ret : ckc_mmio_poll32(addr, RCC_DIVR_RDY, RCC_DIVR_RDY);
}

static int ckc_div_set(const struct ckc_clock *clk, uint32_t div)
{
    uintptr_t addr = ckc_clock_get_addr(clk);
    uint32_t val = 0;
    int ret;

    switch (clk->sfr_type) {
    case CKC_DIV_LSMCU:
        return ckc_div_write(clk, RCC_LSMCUDIVR_DIV, div - 1);
    case CKC_DIV_APB:
        while (1U << val < div) {
            val++;
        }
        return ckc_div_write(clk, RCC_APBDIVR_DIV, val);
    case CKC_DIV_TIMG:
        return ckc_div_write(clk, RCC_TIMGPRER_PRE, div != ckc_timg_calc_div(clk, 0));
    case CKC_DIV_RTC:
        return ckc_reg_set_field(addr, RCC_RTCDIVR_RTCDIV, div - 1, 0);
    default:
        ret = ckc_reg_modify(addr, SSC_CHGCLKREQ_DIVSEL, div == 1 ? SSC_CHGCLKREQ_DIVSEL : 0);
        return ret ? ret
                   : ckc_mmio_poll32(addr, SSC_CHGCLKREQ_DIVSELACK,
                                     div == 1 ? SSC_CHGCLKREQ_DIVSELACK : 0);
    }
}

static int ckc_mux_set(const struct ckc_clock *clk, uint32_t old_sel, uint32_t sel)
{
    uint32_t mask = ckc_mux_descs[clk->sfr_type].mask << clk->bit;
    uintptr_t addr = ckc_clock_get_addr(clk);
    int ret;

    if (clk->sfr_type == CKC_MUX_CPU1) {
        ret = ckc_reg_modify(addr, mask, sel);
        return ret ? ret : ckc_mmio_poll32(addr, SSC_CHGCLKREQ_ACK, sel ? SSC_CHGCLKREQ_ACK : 0);
    }
    if (clk->sfr_type == CKC_MUX_RTC && old_sel) {
        return -EOPNOTSUPP;
    }
    if (clk->offset == RCC_BDCR) {
        return ckc_bdcr_modify(mask, sel << clk->bit);
    }

    return ckc_reg_modify(addr, mask, sel << clk->bit);
}

/* CKC_ICN_LS_MCU gets a larger divisor before its source would make it too fast. */
static int ckc_channel_limit_ls_mcu(const struct ckc_clock *clk, int64_t rate)
{
    const struct ckc_clock *ls_mcu = ckc_clock_get(CKC_ICN_LS_MCU);

    if (clk != ckc_clock_get(CKC_ICN_HS_MCU) || rate <= CKC_LS_MCU_MAX * ckc_div_read(ls_mcu)) {
        return 0;
    }

    return ckc_div_set(ls_mcu, 2);
}

int ckc_ctrl_set(const struct ckc_clock *clk, uint32_t sel, uint32_t div)
{
    int64_t src_rate = ckc_ctrl_get_source_rate(clk, sel);
    struct ckc_ctrl old;
    int ret;

    ckc_ctrl_read(clk, &old);
    if (sel != old.sel && !src_rate) {
        return -ENODEV;
    }
    if (src_rate / div > ckc_ctrl_get_max_rate(clk)) {
        return -EPERM;
    }
    if (sel == old.sel && div == old.div) {
        return 0;
    }

    if (clk->type == CKC_CLK_TYPE_DIV) {
        return ckc_div_set(clk, div);
    }
    if (clk->type == CKC_CLK_TYPE_MUX) {
        return ckc_mux_set(clk, old.sel, sel);
    }

    ret = ckc_channel_limit_ls_mcu(clk, src_rate / div);

    return ret ? ret : ckc_channel_set(clk, sel, div);
}

/* A channel is switched behind its last divider, as the manual recommends. */
static int ckc_channel_set_enable(const struct ckc_clock *clk, bool enable)
{
    uintptr_t findiv = ckc_rcc_addr(RCC_FINDIV_CFGR(clk->bit));
    int ret;

    if (!enable) {
        return clk == ckc_clock_get(CKC_ICN_HS_MCU) ? -EOPNOTSUPP
                                                    : ckc_reg_modify(findiv, RCC_FINDIVCFGR_EN, 0);
    }

    ret = ckc_reg_update(ckc_clock_get_addr(clk), 0, RCC_XBARCFGR_EN, RCC_XBARCFGR_STS);

    return ret ? ret : ckc_reg_modify(findiv, 0, RCC_FINDIVCFGR_EN);
}

int ckc_ctrl_set_enable(const struct ckc_clock *clk, bool enable)
{
    uint32_t mask;

    if (clk->type == CKC_CLK_TYPE_CHANNEL) {
        return ckc_channel_set_enable(clk, enable);
    }

    mask = clk->type == CKC_CLK_TYPE_MUX ? ckc_mux_descs[clk->sfr_type].enable : 0;
    if (!mask) {
        return -ENOENT;
    }
    if (clk->offset == RCC_BDCR) {
        return ckc_bdcr_modify(enable ? 0 : mask, enable ? mask : 0);
    }

    return ckc_reg_modify(ckc_clock_get_addr(clk), enable ? 0 : mask, enable ? mask : 0);
}

/* The peripheral gets its clock by the time the read is done. */
int ckc_periph_set_enable(const struct ckc_clock *clk, bool enable)
{
    uintptr_t addr = ckc_clock_get_addr(clk);
    int ret;

    ret = ckc_reg_modify(addr, enable ? 0 : BIT(clk->bit), enable ? BIT(clk->bit) : 0);
    ckc_mmio_read32(addr);

    return ret;
}

bool ckc_periph_get_enable(const struct ckc_clock *clk)
{
    return ckc_mmio_read32(ckc_clock_get_addr(clk)) & BIT(clk->bit);
}
