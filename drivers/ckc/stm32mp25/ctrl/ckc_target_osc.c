// SPDX-License-Identifier: BSD-3-Clause
/* STM32MP23/25 oscillators and clock inputs. */

#include "ckc_target_osc.h"
#include "ckc_core.h"
#include "ckc_mmio.h"
#include "ckc_reg.h"
#include "ckc_target_offset.h"

/* Crystal, or a clock fed into OSC_IN */
#define CKC_HSE_MIN 16000000
#define CKC_HSE_MAX 48000000

#define CKC_MSI_SLOW 4000000
#define CKC_MSI_FAST 16000000

/* A 32 kHz crystal can take seconds to start. */
#define CKC_LSE_START_TRIES 30U
#define CKC_LSE_START_US    100000U

/* Switch of an oscillator. clear_offset is 0 for a register that is written as a whole. */
struct ckc_osc_switch {
    enum ckc_node_id id;
    uint16_t offset;
    uint16_t clear_offset;
    uint16_t ready_offset;
    uint32_t on;
    uint32_t ready;
};

static const struct ckc_osc_switch ckc_osc_switches[] = {
    { CKC_HSI, RCC_OCENSETR, RCC_OCENCLRR, RCC_OCRDYR, RCC_OCEN_HSION, RCC_OCRDYR_HSIRDY },
    { CKC_HSE, RCC_OCENSETR, RCC_OCENCLRR, RCC_OCRDYR, RCC_OCEN_HSEON, RCC_OCRDYR_HSERDY },
    { CKC_MSI, RCC_D3DCR, 0, RCC_D3DCR, RCC_D3DCR_MSION, RCC_D3DCR_MSIRDY },
    { CKC_LSI, RCC_BDCR, 0, RCC_BDCR, RCC_BDCR_LSION, RCC_BDCR_LSIRDY },
    { CKC_LSE, RCC_BDCR, 0, RCC_BDCR, RCC_BDCR_LSEON, RCC_BDCR_LSERDY },
};

static uintptr_t ckc_rcc_addr(uint32_t offset)
{
    return ckc_mmio_get_base(RCC__SFR) + offset;
}

static const struct ckc_osc_switch *ckc_osc_find_switch(const struct ckc_clock *clk)
{
    uint32_t i;

    for (i = 0; i < sizeof(ckc_osc_switches) / sizeof(ckc_osc_switches[0]); i++) {
        if (clk == ckc_clock_get(ckc_osc_switches[i].id)) {
            return &ckc_osc_switches[i];
        }
    }

    return NULL;
}

int ckc_bdcr_modify(uint32_t clear, uint32_t set)
{
    int ret;

    ret = ckc_reg_modify(ckc_rcc_addr(RCC_BDCR), clear, set);
    if (ret) {
        return ret;
    }

    return (ckc_mmio_read32(ckc_rcc_addr(RCC_BDCR)) & (clear | set)) == set ? 0 : -EIO;
}

void ckc_osc_init(void)
{
    ckc_clock_set_external_rate(ckc_clock_get(CKC_HSE), CKC_HSE_RATE);
}

bool ckc_clock_is_osc(const struct ckc_clock *clk)
{
    return clk->type == CKC_CLK_TYPE_FIXED || clk->type == CKC_CLK_TYPE_MSI ||
           clk->type == CKC_CLK_TYPE_EXTERNAL;
}

int64_t ckc_osc_get_rate(const struct ckc_clock *clk)
{
    if (clk->type == CKC_CLK_TYPE_EXTERNAL) {
        return ckc_clock_get_external_rate(clk);
    }
    if (clk->type == CKC_CLK_TYPE_MSI) {
        return ckc_mmio_read32(ckc_rcc_addr(RCC_BDCR)) & RCC_BDCR_MSIFREQSEL ? CKC_MSI_FAST
                                                                             : CKC_MSI_SLOW;
    }

    return clk->src.fixed_rate;
}

int ckc_osc_round_rate(const struct ckc_clock *clk, int64_t *rate)
{
    bool valid = *rate >= 0;

    if (clk->type == CKC_CLK_TYPE_FIXED) {
        return -ENOENT;
    }
    if (clk->type == CKC_CLK_TYPE_MSI) {
        valid = *rate == CKC_MSI_SLOW || *rate == CKC_MSI_FAST;
    } else if (clk == ckc_clock_get(CKC_HSE)) {
        valid = !*rate || (*rate >= CKC_HSE_MIN && *rate <= CKC_HSE_MAX);
    }

    return valid ? 0 : -ERANGE;
}

/* An external clock is told its rate; the MSI changes between its two rates. */
int ckc_osc_set_rate(const struct ckc_clock *clk, int64_t rate)
{
    int ret;

    ret = ckc_osc_round_rate(clk, &rate);
    if (ret) {
        return ret;
    }
    if (clk->type == CKC_CLK_TYPE_MSI) {
        return ckc_bdcr_modify(rate == CKC_MSI_FAST ? 0 : RCC_BDCR_MSIFREQSEL,
                               rate == CKC_MSI_FAST ? RCC_BDCR_MSIFREQSEL : 0);
    }

    ckc_clock_set_external_rate(clk, rate);

    return 0;
}

static int ckc_osc_write_switch(const struct ckc_osc_switch *osc, bool enable)
{
    if (osc->clear_offset) {
        return ckc_mmio_write32(ckc_rcc_addr(enable ? osc->offset : osc->clear_offset), osc->on, 0);
    }
    if (osc->offset == RCC_BDCR) {
        return ckc_bdcr_modify(enable ? 0 : osc->on, enable ? osc->on : 0);
    }

    return ckc_reg_modify(ckc_rcc_addr(osc->offset), enable ? 0 : osc->on, enable ? osc->on : 0);
}

/* -EBUSY after switching off means that something else, such as a watchdog, keeps it running. */
int ckc_osc_set_enable(const struct ckc_clock *clk, bool enable)
{
    const struct ckc_osc_switch *osc = ckc_osc_find_switch(clk);
    uint32_t tries;
    int ret;

    if (!osc) {
        return -ENOENT;
    }

    ret = ckc_osc_write_switch(osc, enable);
    if (ret) {
        return ret;
    }

    tries = enable && osc->id == CKC_LSE ? CKC_LSE_START_TRIES : 1;
    for (;;) {
        ret = ckc_mmio_poll32(ckc_rcc_addr(osc->ready_offset), osc->ready, enable ? osc->ready : 0);
        if (!ret || !--tries) {
            return ret;
        }
        ckc_delay_us(CKC_LSE_START_US);
    }
}

bool ckc_osc_get_enable(const struct ckc_clock *clk)
{
    const struct ckc_osc_switch *osc = ckc_osc_find_switch(clk);

    return !osc || ckc_mmio_read32(ckc_rcc_addr(osc->offset)) & osc->on;
}
