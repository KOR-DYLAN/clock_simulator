// SPDX-License-Identifier: BSD-3-Clause
/* STM32MP23/25 clocks that select a source, divide it or both, and the peripheral switches. */

#include "ckc_target_ctrl.h"
#include "ckc_core.h"
#include "ckc_mmio.h"
#include "ckc_pll.h"
#include "ckc_reg.h"
#include "ckc_target_offset.h"
#include "ckc_target_osc.h"

/* Highest rates in Hz. The RTC needs less than 4 MHz. */
#define CKC_LS_MCU_MAX 200000000
#define CKC_RTC_MAX    3999999

/* Dividers of a channel: 1, 2, 4 or 1024, then 1 to 64 */
#define CKC_FINDIV_MAX  64U
#define CKC_PREDIV_LAST 3U

static const uint16_t ckc_prediv_div[] = { 1U, 2U, 4U, 1024U };

#define CKC_APB_LOG2_MAX 4U
#define CKC_RTC_DIV_MAX  64U

/* Fields of a source select, before the shift */
struct ckc_mux_desc {
    uint32_t mask;
    uint32_t enable;
};

static const struct ckc_mux_desc ckc_mux_descs[CKC_NUM_MUX_LAYOUTS] = {
    [CKC_MUX_1BIT] = { GENMASK(0, 0), 0U },
    [CKC_MUX_2BIT] = { GENMASK(1, 0), 0U },
    [CKC_MUX_MCO] = { RCC_MCOCFGR_SEL, RCC_MCOCFGR_ON },
    [CKC_MUX_RTC] = { GENMASK(1, 0), RCC_BDCR_RTCCKEN },
    [CKC_MUX_CPU1] = { SSC_CHGCLKREQ_REQ, 0U },
};

static uint32_t ckc_min_div(uint32_t a, uint32_t b)
{
    return (a < b) ? a : b;
}

static uint32_t ckc_max_div(uint32_t a, uint32_t b)
{
    return (a > b) ? a : b;
}

/* Dividers of a channel as an index of ckc_prediv_div[] and a divisor */
struct ckc_channel_div {
    uint32_t pre;
    uint32_t fin;
};

bool ckc_clock_is_ctrl(const struct ckc_clock *clk)
{
    enum ckc_clk_type type = ckc_clock_get_type(clk);

    return (type == CKC_CLK_TYPE_CHANNEL) || (type == CKC_CLK_TYPE_DIV) ||
           (type == CKC_CLK_TYPE_MUX);
}

bool ckc_ctrl_has_divider(const struct ckc_clock *clk)
{
    return ckc_clock_get_type(clk) != CKC_CLK_TYPE_MUX;
}

bool ckc_ctrl_has_switch(const struct ckc_clock *clk)
{
    enum ckc_clk_type type = ckc_clock_get_type(clk);

    return (type == CKC_CLK_TYPE_CHANNEL) ||
           ((type == CKC_CLK_TYPE_MUX) && (ckc_mux_descs[clk->sfr_type].enable != 0U));
}

/* State */

/* The result tells whether the switch is on. fin is 0 for a reserved value of the first divider. */
static bool ckc_channel_read_div(const struct ckc_clock *clk, struct ckc_channel_div *div)
{
    uint32_t pre = ckc_field_get(RCC_PREDIVCFGR_DIV,
                                 ckc_mmio_read32(ckc_rcc_addr(RCC_PREDIV_CFGR(clk->bit))));
    uint32_t findiv = ckc_mmio_read32(ckc_rcc_addr(RCC_FINDIV_CFGR(clk->bit)));
    uint32_t i;

    div->pre = 0U;
    div->fin = 0U;
    for (i = 0U; i < CKC_ARRAY_LEN(ckc_prediv_div); i++) {
        if (ckc_prediv_div[i] == (pre + 1U)) {
            div->pre = i;
            div->fin = ckc_field_get(RCC_FINDIVCFGR_DIV, findiv) + 1U;
        }
    }

    return (findiv & RCC_FINDIVCFGR_EN) != 0U;
}

/* 0 for a reserved register value */
static uint32_t ckc_apb_decode_div(uint32_t reg)
{
    uint32_t val = ckc_field_get(RCC_APBDIVR_DIV, reg);

    return (val <= CKC_APB_LOG2_MAX) ? BIT(val) : 0U;
}

/*
 * The timers run at the bus rate multiplied by 2 or 4, but not above the rate of CKC_ICN_LS_MCU.
 * This is the same as a divisor of that clock.
 */
static uint32_t ckc_timg_calc_div(const struct ckc_clock *clk, uint32_t pre)
{
    enum ckc_node_id apb_id = (clk == ckc_clock_get(CKC_KER_TIMG1)) ? CKC_ICN_APB1 : CKC_ICN_APB2;
    uint32_t apb_reg = ckc_mmio_read32(ckc_clock_get_addr(ckc_clock_get(apb_id)));
    uint32_t apb_div = ckc_apb_decode_div(apb_reg);
    uint32_t factor = 2U;

    if (pre != 0U) {
        factor = 4U;
    }

    return (apb_div > factor) ? (apb_div / factor) : ckc_min_div(apb_div, 1U);
}

static uint32_t ckc_div_read(const struct ckc_clock *clk)
{
    uint32_t reg = ckc_mmio_read32(ckc_clock_get_addr(clk));
    uint32_t div;

    switch (clk->sfr_type) {
    case CKC_DIV_APB:
        div = ckc_apb_decode_div(reg);
        break;
    case CKC_DIV_LSMCU:
        div = (reg & RCC_LSMCUDIVR_DIV) + 1U;
        break;
    case CKC_DIV_TIMG:
        div = ckc_timg_calc_div(clk, reg & RCC_TIMGPRER_PRE);
        break;
    case CKC_DIV_RTC:
        div = ckc_field_get(RCC_RTCDIVR_RTCDIV, reg) + 1U;
        break;
    default:
        div = 2U - ckc_field_get(SSC_CHGCLKREQ_DIVSEL, reg);
        break;
    }

    return div;
}

void ckc_ctrl_read(const struct ckc_clock *clk, struct ckc_ctrl *ctrl)
{
    const struct ckc_mux_desc *mux;
    struct ckc_channel_div div;
    uint32_t reg;

    ctrl->sel = 0U;
    ctrl->div = 1U;
    ctrl->en = true;

    switch (ckc_clock_get_type(clk)) {
    case CKC_CLK_TYPE_CHANNEL:
        reg = ckc_mmio_read32(ckc_clock_get_addr(clk));
        ctrl->en = ckc_channel_read_div(clk, &div) && ((reg & RCC_XBARCFGR_EN) != 0U);
        ctrl->sel = ckc_field_get(RCC_XBARCFGR_SEL, reg);
        ctrl->div = ckc_prediv_div[div.pre] * div.fin;
        break;
    case CKC_CLK_TYPE_DIV:
        ctrl->div = ckc_div_read(clk);
        break;
    default:
        mux = &ckc_mux_descs[clk->sfr_type];
        reg = ckc_mmio_read32(ckc_clock_get_addr(clk));
        ctrl->sel = (reg >> clk->bit) & mux->mask;
        ctrl->en = (mux->enable == 0U) || ((reg & mux->enable) != 0U);
        break;
    }
}

/* Rates */

int64_t ckc_ctrl_get_pll_rate(const struct ckc_clock *clk, const struct ckc_clock *pll)
{
    (void)clk;

    return ckc_pll_clk_get_rate(pll);
}

static int64_t ckc_div_get_max_rate(const struct ckc_clock *clk)
{
    int64_t rate;

    switch (clk->sfr_type) {
    case CKC_DIV_RTC:
        rate = CKC_RTC_MAX;
        break;
    case CKC_DIV_CPU1:
        rate = CKC_CPU1_MAX_RATE;
        break;
    default:
        rate = CKC_LS_MCU_MAX;
        break;
    }

    return rate;
}

int64_t ckc_ctrl_get_max_rate(const struct ckc_clock *clk)
{
    int64_t rate;

    if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_CHANNEL) {
        rate = (int64_t)ckc_channel_max_mhz[clk->bit] * 1000000;
    } else if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_MUX) {
        rate = (clk->sfr_type == CKC_MUX_CPU1) ? CKC_CPU1_MAX_RATE : INT64_MAX;
    } else {
        rate = ckc_div_get_max_rate(clk);
    }

    return rate;
}

/* Divisors */

/* First divider with which the second one reaches at least div, which is not above the largest */
static struct ckc_channel_div ckc_channel_find_div(uint32_t div)
{
    struct ckc_channel_div result = { 0U, 0U };

    while (div > (ckc_prediv_div[result.pre] * CKC_FINDIV_MAX)) {
        result.pre++;
    }
    result.fin = (div + ckc_prediv_div[result.pre] - 1U) / ckc_prediv_div[result.pre];

    return result;
}

static uint32_t ckc_div_round(const struct ckc_clock *clk, uint32_t div)
{
    uint32_t rounded = 1U;

    if (clk->sfr_type == CKC_DIV_RTC) {
        rounded = div;
    } else if (clk->sfr_type == CKC_DIV_TIMG) {
        rounded = ckc_timg_calc_div(clk, 1U);
        if (div > rounded) {
            rounded = ckc_timg_calc_div(clk, 0U);
        }
    } else {
        while (rounded < div) {
            rounded *= 2U;
        }
    }

    return rounded;
}

uint32_t ckc_ctrl_round_div(const struct ckc_clock *clk, uint32_t div)
{
    struct ckc_channel_div channel;
    uint32_t rounded = div;

    if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_CHANNEL) {
        channel = ckc_channel_find_div(div);
        rounded = ckc_prediv_div[channel.pre] * channel.fin;
    } else if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_DIV) {
        rounded = ckc_div_round(clk, div);
    } else {
        /* a source select divides by 1 */
    }

    return rounded;
}

static uint32_t ckc_div_get_max(const struct ckc_clock *clk)
{
    uint32_t div;

    switch (clk->sfr_type) {
    case CKC_DIV_APB:
        div = BIT(CKC_APB_LOG2_MAX);
        break;
    case CKC_DIV_TIMG:
        div = ckc_timg_calc_div(clk, 0U);
        break;
    case CKC_DIV_RTC:
        div = CKC_RTC_DIV_MAX;
        break;
    default:
        div = 2U;
        break;
    }

    return div;
}

uint32_t ckc_ctrl_get_max_div(const struct ckc_clock *clk)
{
    uint32_t div = 1U;

    if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_CHANNEL) {
        div = ckc_prediv_div[CKC_PREDIV_LAST] * CKC_FINDIV_MAX;
    } else if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_DIV) {
        div = ckc_div_get_max(clk);
    } else {
        /* a source select divides by 1 */
    }

    return div;
}

/* Changes */

/* Write a divider of a channel; its busy bit is in a register of its own. */
static int ckc_channel_write_div(uint32_t offset, uint32_t mask, uint32_t val, uint32_t status,
                                 uint32_t busy)
{
    int ret;

    ret = ckc_mmio_poll32(ckc_rcc_addr(status), busy, 0U);
    ret = (ret != 0) ? ret : ckc_reg_modify(ckc_rcc_addr(offset), mask, ckc_field_prep(mask, val));

    return (ret != 0) ? ret : ckc_mmio_poll32(ckc_rcc_addr(status), busy, 0U);
}

/* old.fin is 0 for a reserved value of the first divider, which has to go in any case. */
static int ckc_channel_write_divs(const struct ckc_clock *clk, struct ckc_channel_div *old,
                                  uint32_t pre, uint32_t fin)
{
    uint32_t busy = BIT((uint32_t)clk->bit % 32U);
    int ret = 0;

    if ((old->fin == 0U) || (pre != old->pre)) {
        ret = ckc_channel_write_div(RCC_PREDIV_CFGR(clk->bit), RCC_PREDIVCFGR_DIV,
                                    ckc_prediv_div[pre] - 1U, RCC_PREDIV_SR(clk->bit), busy);
    }
    if ((ret == 0) && (fin != old->fin)) {
        ret = ckc_channel_write_div(RCC_FINDIV_CFGR(clk->bit), RCC_FINDIVCFGR_DIV, fin - 1U,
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
    struct ckc_channel_div end = ckc_channel_find_div(div);
    struct ckc_channel_div cur;
    int ret;

    (void)ckc_channel_read_div(clk, &cur);

    ret = ckc_channel_write_divs(clk, &cur, ckc_max_div(end.pre, cur.pre),
                                 ckc_max_div(end.fin, cur.fin));
    if (ret == 0) {
        ret = ckc_reg_set_field(ckc_clock_get_addr(clk), RCC_XBARCFGR_SEL, sel, RCC_XBARCFGR_STS);
    }

    return (ret != 0) ? ret : ckc_channel_write_divs(clk, &cur, end.pre, end.fin);
}

/* Write a bus divider and wait until it is taken over. */
static int ckc_div_write(const struct ckc_clock *clk, uint32_t mask, uint32_t val)
{
    uintptr_t addr = ckc_clock_get_addr(clk);
    int ret;

    ret = ckc_reg_modify(addr, mask, ckc_field_prep(mask, val));

    return (ret != 0) ? ret : ckc_mmio_poll32(addr, RCC_DIVR_RDY, RCC_DIVR_RDY);
}

/* The divider of CPU1 is 1 or 2: a bit, which another one acknowledges. */
static int ckc_cpu1_set_div(const struct ckc_clock *clk, uint32_t div)
{
    uint32_t set = (div == 1U) ? SSC_CHGCLKREQ_DIVSEL : 0U;
    uint32_t ack = (div == 1U) ? SSC_CHGCLKREQ_DIVSELACK : 0U;
    uintptr_t addr = ckc_clock_get_addr(clk);
    int ret;

    ret = ckc_reg_modify(addr, SSC_CHGCLKREQ_DIVSEL, set);

    return (ret != 0) ? ret : ckc_mmio_poll32(addr, SSC_CHGCLKREQ_DIVSELACK, ack);
}

static int ckc_div_set(const struct ckc_clock *clk, uint32_t div)
{
    uint32_t val = 0U;
    int ret;

    switch (clk->sfr_type) {
    case CKC_DIV_LSMCU:
        ret = ckc_div_write(clk, RCC_LSMCUDIVR_DIV, div - 1U);
        break;
    case CKC_DIV_APB:
        while (BIT(val) < div) {
            val++;
        }
        ret = ckc_div_write(clk, RCC_APBDIVR_DIV, val);
        break;
    case CKC_DIV_TIMG:
        if (div != ckc_timg_calc_div(clk, 0U)) {
            val = 1U;
        }
        ret = ckc_div_write(clk, RCC_TIMGPRER_PRE, val);
        break;
    case CKC_DIV_RTC:
        ret = ckc_reg_set_field(ckc_clock_get_addr(clk), RCC_RTCDIVR_RTCDIV, div - 1U, 0U);
        break;
    default:
        ret = ckc_cpu1_set_div(clk, div);
        break;
    }

    return ret;
}

static int ckc_mux_set(const struct ckc_clock *clk, uint32_t old_sel, uint32_t sel)
{
    uint32_t mask = ckc_mux_descs[clk->sfr_type].mask << clk->bit;
    uint32_t ack = (sel != 0U) ? SSC_CHGCLKREQ_ACK : 0U;
    uintptr_t addr = ckc_clock_get_addr(clk);
    int ret;

    if (clk->sfr_type == CKC_MUX_CPU1) {
        ret = ckc_reg_modify(addr, mask, sel);
        if (ret == 0) {
            ret = ckc_mmio_poll32(addr, SSC_CHGCLKREQ_ACK, ack);
        }
    } else if ((clk->sfr_type == CKC_MUX_RTC) && (old_sel != 0U)) {
        ret = -EOPNOTSUPP;
    } else if (clk->offset == RCC_BDCR) {
        ret = ckc_bdcr_modify(mask, sel << clk->bit);
    } else {
        ret = ckc_reg_modify(addr, mask, sel << clk->bit);
    }

    return ret;
}

/* CKC_ICN_LS_MCU gets a larger divisor before its source would make it too fast. */
static int ckc_channel_limit_ls_mcu(const struct ckc_clock *clk, int64_t rate)
{
    const struct ckc_clock *ls_mcu = ckc_clock_get(CKC_ICN_LS_MCU);
    int64_t max_rate;
    int ret = 0;

    if (clk == ckc_clock_get(CKC_ICN_HS_MCU)) {
        max_rate = CKC_LS_MCU_MAX * (int64_t)ckc_div_read(ls_mcu);
        if (rate > max_rate) {
            ret = ckc_div_set(ls_mcu, 2U);
        }
    }

    return ret;
}

int ckc_ctrl_set(const struct ckc_clock *clk, const struct ckc_ctrl *old,
                 const struct ckc_ctrl_choice *choice)
{
    int ret;

    if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_DIV) {
        ret = ckc_div_set(clk, choice->div);
    } else if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_MUX) {
        ret = ckc_mux_set(clk, old->sel, choice->sel);
    } else {
        ret = ckc_channel_limit_ls_mcu(clk, choice->rate);
        if (ret == 0) {
            ret = ckc_channel_set(clk, choice->sel, choice->div);
        }
    }

    return ret;
}

/* A channel is switched behind its last divider, as the manual recommends. */
static int ckc_channel_set_enable(const struct ckc_clock *clk, bool enable)
{
    uintptr_t findiv = ckc_rcc_addr(RCC_FINDIV_CFGR(clk->bit));
    int ret;

    if (enable) {
        ret = ckc_reg_update(ckc_clock_get_addr(clk), 0U, RCC_XBARCFGR_EN, RCC_XBARCFGR_STS);
        if (ret == 0) {
            ret = ckc_reg_modify(findiv, 0U, RCC_FINDIVCFGR_EN);
        }
    } else if (clk == ckc_clock_get(CKC_ICN_HS_MCU)) {
        ret = -EOPNOTSUPP;
    } else {
        ret = ckc_reg_modify(findiv, RCC_FINDIVCFGR_EN, 0U);
    }

    return ret;
}

static int ckc_mux_set_enable(const struct ckc_clock *clk, bool enable)
{
    uint32_t mask = ckc_mux_descs[clk->sfr_type].enable;
    uint32_t clear = enable ? 0U : mask;
    uint32_t set = enable ? mask : 0U;

    return (clk->offset == RCC_BDCR) ? ckc_bdcr_modify(clear, set)
                                     : ckc_reg_modify(ckc_clock_get_addr(clk), clear, set);
}

int ckc_ctrl_set_enable(const struct ckc_clock *clk, const struct ckc_ctrl *old, bool enable)
{
    bool channel = (ckc_clock_get_type(clk) == CKC_CLK_TYPE_CHANNEL);

    (void)old;

    return channel ? ckc_channel_set_enable(clk, enable) : ckc_mux_set_enable(clk, enable);
}

/* The peripheral gets its clock by the time the read is done. */
int ckc_periph_set_enable(const struct ckc_clock *clk, bool enable)
{
    uintptr_t addr = ckc_clock_get_addr(clk);
    uint32_t mask = BIT(clk->bit);
    int ret;

    ret = ckc_reg_modify(addr, enable ? 0U : mask, enable ? mask : 0U);
    (void)ckc_mmio_read32(addr);

    return ret;
}

bool ckc_periph_get_enable(const struct ckc_clock *clk)
{
    return (ckc_mmio_read32(ckc_clock_get_addr(clk)) & BIT(clk->bit)) != 0U;
}
