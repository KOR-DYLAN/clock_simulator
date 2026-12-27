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
    uint32_t i;

    for (i = 0U; i < CKC_ARRAY_LEN(switches); i++) {
        if (clk == ckc_clock_get(switches[i].id)) {
            return &switches[i];
        }
    }

    return NULL;
}

int ckc_bdcr_modify(uint32_t clear, uint32_t set)
{
    uint32_t reg;
    int ret;

    ret = ckc_reg_modify(ckc_rcc_addr(RCC_BDCR), clear, set);
    if (ret != 0) {
        return ret;
    }
    reg = ckc_mmio_read32(ckc_rcc_addr(RCC_BDCR));

    return ((reg & (clear | set)) == set) ? 0 : -EIO;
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
    uint32_t reg;

    if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_EXTERNAL) {
        return ckc_clock_get_external_rate(clk);
    }
    if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_MSI) {
        reg = ckc_mmio_read32(ckc_rcc_addr(RCC_BDCR));
        return ((reg & RCC_BDCR_MSIFREQSEL) != 0U) ? CKC_MSI_FAST : CKC_MSI_SLOW;
    }

    return (int64_t)clk->src.fixed_rate;
}

int ckc_osc_round_rate(const struct ckc_clock *clk, int64_t *rate)
{
    bool valid;

    if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_FIXED) {
        return -ENOENT;
    }
    if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_MSI) {
        valid = (*rate == CKC_MSI_SLOW) || (*rate == CKC_MSI_FAST);
    } else if (clk == ckc_clock_get(CKC_HSE)) {
        valid = (*rate == 0) || ((*rate >= CKC_HSE_MIN) && (*rate <= CKC_HSE_MAX));
    } else {
        valid = (*rate >= 0);
    }

    return valid ? 0 : -ERANGE;
}

/* An external clock is told its rate; the MSI changes between its two rates. */
int ckc_osc_set_rate(const struct ckc_clock *clk, int64_t rate)
{
    int64_t new_rate = rate;
    int ret;

    ret = ckc_osc_round_rate(clk, &new_rate);
    if (ret != 0) {
        return ret;
    }
    if (ckc_clock_get_type(clk) == CKC_CLK_TYPE_MSI) {
        return ckc_bdcr_modify((new_rate == CKC_MSI_FAST) ? 0U : RCC_BDCR_MSIFREQSEL,
                               (new_rate == CKC_MSI_FAST) ? RCC_BDCR_MSIFREQSEL : 0U);
    }

    ckc_clock_set_external_rate(clk, new_rate);

    return 0;
}

static int ckc_osc_write_switch(const struct ckc_osc_switch *osc, bool enable)
{
    if (osc->clear_offset != 0U) {
        return ckc_mmio_write32(ckc_rcc_addr(enable ? osc->offset : osc->clear_offset), osc->on,
                                0U);
    }
    if (osc->offset == RCC_BDCR) {
        return ckc_bdcr_modify(enable ? 0U : osc->on, enable ? osc->on : 0U);
    }

    return ckc_reg_modify(ckc_rcc_addr(osc->offset), enable ? 0U : osc->on, enable ? osc->on : 0U);
}

/* -EBUSY after switching off means that something else, such as a watchdog, keeps it running. */
int ckc_osc_set_enable(const struct ckc_clock *clk, bool enable)
{
    const struct ckc_osc_switch *osc = ckc_osc_find_switch(clk);
    uint32_t tries = 1U;
    uint32_t ready;
    int ret;

    if (osc == NULL) {
        return -ENOENT;
    }

    ret = ckc_osc_write_switch(osc, enable);
    if (ret != 0) {
        return ret;
    }

    if (enable && (osc->id == CKC_LSE)) {
        tries = CKC_LSE_START_TRIES;
    }
    ready = enable ? osc->ready : 0U;
    ret = ckc_mmio_poll32(ckc_rcc_addr(osc->ready_offset), osc->ready, ready);
    while ((ret != 0) && (tries > 1U)) {
        ckc_delay_us(CKC_LSE_START_US);
        ret = ckc_mmio_poll32(ckc_rcc_addr(osc->ready_offset), osc->ready, ready);
        tries--;
    }

    return ret;
}

bool ckc_osc_get_enable(const struct ckc_clock *clk)
{
    const struct ckc_osc_switch *osc = ckc_osc_find_switch(clk);

    if (osc == NULL) {
        return true;
    }

    return (ckc_mmio_read32(ckc_rcc_addr(osc->offset)) & osc->on) != 0U;
}
