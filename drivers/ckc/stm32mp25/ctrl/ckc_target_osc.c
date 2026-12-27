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

static const struct ckc_osc_switch *ckc_osc_find_switch(const struct ckc_clock *clk)
{
    static const struct ckc_osc_switch switches[] = {
        { CKC_HSI, RCC_OCENSETR, RCC_OCENCLRR, RCC_OCRDYR, RCC_OCEN_HSION, RCC_OCRDYR_HSIRDY },
        { CKC_HSE, RCC_OCENSETR, RCC_OCENCLRR, RCC_OCRDYR, RCC_OCEN_HSEON, RCC_OCRDYR_HSERDY },
        { CKC_MSI, RCC_D3DCR, 0U, RCC_D3DCR, RCC_D3DCR_MSION, RCC_D3DCR_MSIRDY },
        { CKC_LSI, RCC_BDCR, 0U, RCC_BDCR, RCC_BDCR_LSION, RCC_BDCR_LSIRDY },
        { CKC_LSE, RCC_BDCR, 0U, RCC_BDCR, RCC_BDCR_LSEON, RCC_BDCR_LSERDY },
    };
    const struct ckc_osc_switch *found = NULL;
    uint32_t i;

    for (i = 0U; i < CKC_ARRAY_LEN(switches); i++) {
        if (clk == ckc_clock_get(switches[i].id)) {
            found = &switches[i];
            break;
        }
    }

    return found;
}

int ckc_bdcr_modify(uint32_t clear, uint32_t set)
{
    uint32_t reg;
    int ret;

    ret = ckc_reg_modify(ckc_rcc_addr(RCC_BDCR), clear, set);
    if (ret == 0) {
        reg = ckc_mmio_read32(ckc_rcc_addr(RCC_BDCR));
        ret = ((reg & (clear | set)) == set) ? 0 : -EIO;
    }

    return ret;
}

void ckc_osc_init(void)
{
    ckc_clock_set_external_rate(ckc_clock_get(CKC_HSE), CKC_HSE_RATE);
}

bool ckc_clock_is_osc(const struct ckc_clock *clk)
{
    enum ckc_clk_type type = ckc_clock_get_type(clk);

    return (type == CKC_CLK_TYPE_FIXED) || (type == CKC_CLK_TYPE_MSI) ||
           (type == CKC_CLK_TYPE_EXTERNAL);
}

int64_t ckc_osc_get_rate(const struct ckc_clock *clk)
{
    int64_t rate;
    uint32_t reg;

    if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_EXTERNAL) {
        rate = ckc_clock_get_external_rate(clk);
    } else if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_MSI) {
        reg = ckc_mmio_read32(ckc_rcc_addr(RCC_BDCR));
        if ((reg & RCC_BDCR_MSIFREQSEL) != 0U) {
            rate = CKC_MSI_FAST;
        } else {
            rate = CKC_MSI_SLOW;
        }
    } else {
        rate = (int64_t)clk->src.fixed_rate;
    }

    return rate;
}

int ckc_osc_round_rate(const struct ckc_clock *clk, int64_t *rate)
{
    bool fixed = (ckc_clock_get_type(clk) == CKC_CLK_TYPE_FIXED);
    bool valid;
    int ret;

    if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_MSI) {
        valid = (*rate == CKC_MSI_SLOW) || (*rate == CKC_MSI_FAST);
    } else if (clk == ckc_clock_get(CKC_HSE)) {
        valid = (*rate == 0) || ((*rate >= CKC_HSE_MIN) && (*rate <= CKC_HSE_MAX));
    } else {
        valid = (*rate >= 0);
    }

    if (fixed) {
        ret = -ENOENT;
    } else if (valid) {
        ret = 0;
    } else {
        ret = -ERANGE;
    }

    return ret;
}

/* An external clock is told its rate; the MSI changes between its two rates. */
int ckc_osc_set_rate(const struct ckc_clock *clk, int64_t rate)
{
    int64_t new_rate = rate;
    int ret;

    ret = ckc_osc_round_rate(clk, &new_rate);
    if (ret == 0) {
        if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_MSI) {
            ret = ckc_bdcr_modify((new_rate == CKC_MSI_FAST) ? 0U : RCC_BDCR_MSIFREQSEL,
                                  (new_rate == CKC_MSI_FAST) ? RCC_BDCR_MSIFREQSEL : 0U);
        } else {
            ckc_clock_set_external_rate(clk, new_rate);
        }
    }

    return ret;
}

static int ckc_osc_write_switch(const struct ckc_osc_switch *osc, bool enable)
{
    uint32_t clear = enable ? 0U : osc->on;
    uint32_t set = enable ? osc->on : 0U;
    int ret;

    if (osc->clear_offset != 0U) {
        ret = ckc_mmio_write32(ckc_rcc_addr(enable ? osc->offset : osc->clear_offset), osc->on, 0U);
    } else if (osc->offset == RCC_BDCR) {
        ret = ckc_bdcr_modify(clear, set);
    } else {
        ret = ckc_reg_modify(ckc_rcc_addr(osc->offset), clear, set);
    }

    return ret;
}

static int ckc_osc_wait_ready(const struct ckc_osc_switch *osc, bool enable)
{
    uint32_t ready = enable ? osc->ready : 0U;
    uint32_t tries = 1U;
    int ret;

    if (enable && (osc->id == CKC_LSE)) {
        tries = CKC_LSE_START_TRIES;
    }

    ret = ckc_mmio_poll32(ckc_rcc_addr(osc->ready_offset), osc->ready, ready);
    while ((ret != 0) && (tries > 1U)) {
        ckc_delay_us(CKC_LSE_START_US);
        ret = ckc_mmio_poll32(ckc_rcc_addr(osc->ready_offset), osc->ready, ready);
        tries--;
    }

    return ret;
}

/* -EBUSY after switching off means that something else, such as a watchdog, keeps it running. */
int ckc_osc_set_enable(const struct ckc_clock *clk, bool enable)
{
    const struct ckc_osc_switch *osc = ckc_osc_find_switch(clk);
    int ret = -ENOENT;

    if (osc != NULL) {
        ret = ckc_osc_write_switch(osc, enable);
        if (ret == 0) {
            ret = ckc_osc_wait_ready(osc, enable);
        }
    }

    return ret;
}

bool ckc_osc_get_enable(const struct ckc_clock *clk)
{
    const struct ckc_osc_switch *osc = ckc_osc_find_switch(clk);
    bool enable = true;

    if (osc != NULL) {
        enable = (ckc_mmio_read32(ckc_rcc_addr(osc->offset)) & osc->on) != 0U;
    }

    return enable;
}
