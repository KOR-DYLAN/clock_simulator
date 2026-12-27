// SPDX-License-Identifier: BSD-3-Clause
/* SAMA7G5 oscillators, the choice between them, and the ratio of the CPU clock. */

#include "ckc_target_osc.h"
#include "ckc_core.h"
#include "ckc_ctrl.h"
#include "ckc_mmio.h"
#include "ckc_reg.h"
#include "ckc_target_offset.h"

/* Crystal, or a clock fed into XIN */
#define CKC_MAIN_XTAL_MIN 12000000
#define CKC_MAIN_XTAL_MAX 50000000

/* 10 ms in units of 8 slow RC cycles, for the fastest slow RC of 35 kHz */
#define CKC_MAIN_XTAL_START 44U
#define CKC_MAIN_XTAL_START_US 13000U

/* 5 cycles of the slowest slow clock */
#define CKC_TD_SLCK_SETTLE_US 180U

/* The CPU clock is FCLK * n / 16. */
#define CKC_CPU_RATIO_MAX 16

void ckc_osc_init(void)
{
    ckc_clock_set_external_rate(ckc_clock_get(CKC_MAIN_XTAL), CKC_MAIN_XTAL_RATE);
}

static uintptr_t ckc_osc_get_mor_addr(void)
{
    return ckc_mmio_get_base(PMC__SFR) + CKGR_MOR;
}

/* The key never reads back, and the mode commands must not be repeated. */
static int ckc_osc_modify_mor(uint32_t clear, uint32_t set)
{
    uint32_t mask = clear | CKGR_MOR_KEY | CKGR_MOR_ULP1 | CKGR_MOR_ULP2;
    uint32_t val;
    int ret;

    ckc_lock();
    val = (ckc_mmio_read32(ckc_osc_get_mor_addr()) & ~mask) | set;
    ret = ckc_mmio_write32(ckc_osc_get_mor_addr(),
                           val | ckc_field_prep(CKGR_MOR_KEY, CKGR_MOR_KEY_PASSWD),
                           set | (mask & ~CKGR_MOR_KEY));
    ckc_unlock();

    return ret;
}

static int ckc_osc_wait_status(uint32_t mask)
{
    return ckc_mmio_poll32(ckc_mmio_get_base(PMC__SFR) + PMC_SR, mask, mask);
}

bool ckc_clock_is_osc(const struct ckc_clock *clk)
{
    enum ckc_clk_type type = ckc_clock_get_type(clk);

    return (type == CKC_CLK_TYPE_FIXED) || (type == CKC_CLK_TYPE_EXTERNAL) ||
           (type == CKC_CLK_TYPE_RATIO);
}

int64_t ckc_osc_get_rate(const struct ckc_clock *clk)
{
    int64_t ratio;
    uint32_t reg;

    if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_EXTERNAL) {
        return ckc_clock_get_external_rate(clk);
    }
    if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_FIXED) {
        return (int64_t)clk->src.fixed_rate;
    }

    reg = ckc_mmio_read32(ckc_clock_get_addr(clk));

    ratio = (int64_t)ckc_field_get(PMC_CPU_RATIO_RATIO, reg) + 1;

    return (ckc_clock_get_source_rate(clk, 0U) * ratio) / CKC_CPU_RATIO_MAX;
}

/* Highest n that does not make the CPU faster than rate, and the rate with it */
static int ckc_cpu_find_ratio(const struct ckc_clock *clk, int64_t *rate, uint32_t *ratio)
{
    int64_t src_rate = ckc_clock_get_source_rate(clk, 0U);
    int64_t n = CKC_CPU_RATIO_MAX;

    if ((src_rate == 0) || (*rate <= 0)) {
        return -EPERM;
    }
    if (*rate < src_rate) {
        n = (((*rate + 1) * CKC_CPU_RATIO_MAX) - 1) / src_rate;
    }
    if (n == 0) {
        return -EPERM;
    }
    *rate = (src_rate * n) / CKC_CPU_RATIO_MAX;
    *ratio = (uint32_t)n;

    return 0;
}

int ckc_osc_round_rate(const struct ckc_clock *clk, int64_t *rate)
{
    uint32_t ratio;

    if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_RATIO) {
        return ckc_cpu_find_ratio(clk, rate, &ratio);
    }
    if (ckc_clock_get_type(clk) != CKC_CLK_TYPE_EXTERNAL) {
        return -ENOENT;
    }

    if (*rate == 0) {
        return 0;
    }

    return ((*rate < CKC_MAIN_XTAL_MIN) || (*rate > CKC_MAIN_XTAL_MAX)) ? -ERANGE : 0;
}

int ckc_osc_set_rate(const struct ckc_clock *clk, int64_t rate)
{
    int64_t new_rate = rate;
    uint32_t ratio;
    int ret;

    if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_RATIO) {
        ret = ckc_cpu_find_ratio(clk, &new_rate, &ratio);
        if (ret != 0) {
            return ret;
        }
        return ckc_reg_set_field(ckc_clock_get_addr(clk), PMC_CPU_RATIO_RATIO, ratio - 1U, 0U);
    }

    ret = ckc_osc_round_rate(clk, &new_rate);
    if (ret == 0) {
        ckc_clock_set_external_rate(clk, new_rate);
    }

    return ret;
}

static int ckc_osc_set_main_xtal(bool enable)
{
    int ret;

    if (enable) {
        ret = ckc_osc_modify_mor(CKGR_MOR_MOSCXTST,
                                 CKGR_MOR_MOSCXTEN |
                                     ckc_field_prep(CKGR_MOR_MOSCXTST, CKC_MAIN_XTAL_START));
        if (ret != 0) {
            return ret;
        }
        ckc_delay_us(CKC_MAIN_XTAL_START_US);
        return ckc_osc_wait_status(PMC_SR_MOSCXTS);
    }

    /* the failure detector has to be off before the crystal */
    ret = ckc_osc_modify_mor(CKGR_MOR_CFDEN, 0U);

    return (ret != 0) ? ret : ckc_osc_modify_mor(CKGR_MOR_MOSCXTEN, 0U);
}

int ckc_osc_set_enable(const struct ckc_clock *clk, bool enable)
{
    int ret;

    if ((clk != ckc_clock_get(CKC_MAIN_XTAL)) && (clk != ckc_clock_get(CKC_MAIN_RC))) {
        return -ENOENT;
    }
    if (enable == ckc_osc_get_enable(clk)) {
        return 0;
    }
    if (clk == ckc_clock_get(CKC_MAIN_XTAL)) {
        return ckc_osc_set_main_xtal(enable);
    }

    ret = ckc_osc_modify_mor(enable ? 0U : CKGR_MOR_MOSCRCEN, enable ? CKGR_MOR_MOSCRCEN : 0U);

    return ((ret != 0) || !enable) ? ret : ckc_osc_wait_status(PMC_SR_MOSCRCS);
}

/* TD_SLCK has a register of its own, MAINCK is a field of the main oscillators. */
static bool ckc_osc_is_slow_mux(const struct ckc_clock *clk)
{
    return clk == ckc_clock_get(CKC_TD_SLCK);
}

/* The 32.768 kHz oscillator starts with the backup supply; it reports on. */
bool ckc_osc_get_enable(const struct ckc_clock *clk)
{
    if (clk == ckc_clock_get(CKC_MAIN_XTAL)) {
        return (ckc_mmio_read32(ckc_osc_get_mor_addr()) & CKGR_MOR_MOSCXTEN) != 0U;
    }
    if (clk == ckc_clock_get(CKC_MAIN_RC)) {
        return (ckc_mmio_read32(ckc_osc_get_mor_addr()) & CKGR_MOR_MOSCRCEN) != 0U;
    }

    return true;
}

int ckc_osc_set_select(const struct ckc_clock *clk, uint32_t sel)
{
    int ret;

    if (ckc_osc_is_slow_mux(clk)) {
        ret = ckc_reg_set_field(ckc_clock_get_addr(clk), SCKC_CR_TD_OSCSEL, sel, 0U);
        if (ret == 0) {
            ckc_delay_us(CKC_TD_SLCK_SETTLE_US);
        }
        return ret;
    }

    ret = ckc_osc_modify_mor((sel != 0U) ? 0U : CKGR_MOR_MOSCSEL,
                             (sel != 0U) ? CKGR_MOR_MOSCSEL : 0U);

    return (ret != 0) ? ret : ckc_osc_wait_status(PMC_SR_MOSCSELS);
}

uint32_t ckc_osc_get_select(const struct ckc_clock *clk)
{
    uint32_t mask = ckc_osc_is_slow_mux(clk) ? SCKC_CR_TD_OSCSEL : CKGR_MOR_MOSCSEL;

    return ckc_field_get(mask, ckc_mmio_read32(ckc_clock_get_addr(clk)));
}
