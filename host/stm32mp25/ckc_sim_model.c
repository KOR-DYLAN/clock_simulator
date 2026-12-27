// SPDX-License-Identifier: BSD-3-Clause
/*
 * STM32MP23/25 RCC and CPU1 clock control as the driver sees them.
 *
 * Answers status reads and checks after every write that the clocks stay within the limits of the
 * reference manual and that no clock is changed or stopped while it is in use. The rates are
 * calculated here a second time, from the registers alone, so that a mistake of the driver does not
 * hide itself.
 *
 * Every write is allowed: the register protection (RIF) is not modelled, and RCC_BDCR only when a
 * test asks for it.
 */

#include <string.h>

#include "ckc_sim_backup.h"
#include "ckc_sim_model.h"
#include "ckc_clock.h"
#include "ckc_target_offset.h"

#define NUM_PLLS     9U /* index 0 is not used */
#define NUM_RCC_REGS (0x1420U / 4U)
#define NUM_SSC_REGS (0x0200U / 4U)

#define REG(offset) ((offset) / 4U)

#define LS_MCU_MAX 200000000ULL
#define RTC_MAX    4000000ULL

/* Bits of RCC_OCENSETR, and the one that no write clears */
#define OCEN_ALL    0x00000FE3U
#define OCEN_HSECSS 0x00000800U

static uint32_t rcc[NUM_RCC_REGS];
static uint32_t ssc[NUM_SSC_REGS];
static uint64_t channel_rates[CKC_NUM_CHANNELS];
static bool backup_is_protected;

/* Highest rates in MHz */
static const uint16_t channel_max[CKC_NUM_CHANNELS] = {
    400, 200, 600, 400, 300, 400, 600, 100, /* 0 */
    100, 100, 133, 200, 200, 100, 100, 133, /* 8 */
    200, 133, 133, 133, 100, 100, 100, 133, /* 16 */
    133, 133, 133, 314, 27, 333, 20, 27, /* 24 */
    27, 64, 25, 64, 133, 133, 133, 133, /* 32 */
    100, 100, 133, 64, 200, 400, 133, 133, /* 40 */
    133, 133, 200, 200, 200, 200, 125, 125, /* 48 */
    200, 24, 24, 600, 50, 160, 160, 400, /* 56 */
};

/* Sources each channel accepts, as a mask of select values */
static const uint16_t channel_sources[CKC_NUM_CHANNELS] = {
    0x00FF, 0x00FF, 0x00FF, 0x00FF, 0x00FF, 0x00FF, 0x00FF, 0x603F, /* 0 */
    0x07FF, 0x07FF, 0x17FF, 0x013F, 0x05BF, 0x05BF, 0x05BF, 0x05BF, /* 8 */
    0x17FF, 0x17FF, 0x17FF, 0x07FF, 0x07FF, 0x07FF, 0x07FF, 0x1FFF, /* 16 */
    0x1FFF, 0x1FFF, 0x027F, 0x003F, 0x027F, 0x003F, 0x027F, 0x027F, /* 24 */
    0x027F, 0x037F, 0x027F, 0x037F, 0x05BF, 0x17FF, 0x05BF, 0x07FF, /* 32 */
    0x603F, 0x603F, 0x07FF, 0x003F, 0x003F, 0x003F, 0x07FF, 0x003F, /* 40 */
    0x003F, 0x003F, 0x003F, 0x013F, 0x013F, 0x013F, 0x003F, 0x003F, /* 48 */
    0x07FF, 0x027F, 0x027F, 0x003F, 0x003F, 0x7FFF, 0x7FFF, 0x07FF, /* 56 */
};

/* Registers with the reset value 4: a peripheral keeps its clock while the CPU sleeps */
static const uint16_t sleep_ranges[][2] = {
    { 0x04F0, 0x04FC }, { 0x0504, 0x051C }, { 0x0524, 0x0578 }, { 0x0580, 0x0584 },
    { 0x0700, 0x07D0 }, { 0x07D8, 0x07E0 }, { 0x07E8, 0x07EC }, { 0x07FC, 0x0814 },
    { 0x081C, 0x0824 }, { 0x0830, 0x0844 }, { 0x0850, 0x0850 }, { 0x0858, 0x0868 },
    { 0x0870, 0x08A0 }, { 0x08A8, 0x08AC }, { 0x08B4, 0x08C0 }, { 0x08C8, 0x08D4 },
};

static const struct {
    uint16_t offset;
    uint32_t value;
} reset_values[] = {
    { 0x0440, 0x00000020 }, { 0x049C, 0x00000001 }, { 0x04D4, 0x00000005 }, { 0x04D8, 0x00000005 },
    { 0x04DC, 0x00000005 }, { 0x04E4, 0x00000005 }, { 0x0500, 0x00000006 }, { 0x07F0, 0x00000A44 },
    { 0x07F4, 0x00000A44 }, { 0x0818, 0x00400044 },
};

void ckc_sim_protect_backup(bool protect)
{
    backup_is_protected = protect;
}

static uint32_t get(uint32_t mask, uint32_t reg)
{
    return (reg & mask) / (mask & (~mask + 1));
}

static uint32_t rcc_reg(uint32_t offset)
{
    return rcc[REG(offset)];
}

/* Rates; 0 for a clock that does not run */

static uint64_t hsi_rate(void)
{
    return rcc_reg(RCC_OCENSETR) & RCC_OCEN_HSION ? 64000000 : 0;
}

static uint64_t hse_rate(void)
{
    return rcc_reg(RCC_OCENSETR) & RCC_OCEN_HSEON
               ? (uint64_t)*ckc_clock_table[CKC_HSE].src.external_rate
               : 0;
}

static uint64_t msi_rate(void)
{
    if (!(rcc_reg(RCC_D3DCR) & RCC_D3DCR_MSION)) {
        return 0;
    }

    return rcc_reg(RCC_BDCR) & RCC_BDCR_MSIFREQSEL ? 16000000 : 4000000;
}

static uint64_t lsi_rate(void)
{
    return rcc_reg(RCC_BDCR) & RCC_BDCR_LSION ? 32000 : 0;
}

static uint64_t lse_rate(void)
{
    return rcc_reg(RCC_BDCR) & RCC_BDCR_LSEON ? 32768 : 0;
}

static uint64_t pll_ref_rate(uint32_t pll)
{
    static const uint8_t muxsel[NUM_PLLS] = { 0, 5, 6, 7, 0, 1, 2, 3, 4 };

    switch (rcc_reg(RCC_MUXSELCFGR) >> (4 * muxsel[pll]) & 3) {
    case 0:
        return hsi_rate();
    case 1:
        return hse_rate();
    case 2:
        return msi_rate();
    default:
        return 0;
    }
}

static uint32_t pll_reg(uint32_t pll, uint32_t offset)
{
    return rcc_reg(RCC_PLL_CFGR1(pll) + offset);
}

static bool pll_is_on(uint32_t pll)
{
    if (pll == 1) {
        return ssc[REG(SSC_PLL_EN)] & SSC_PLL_EN_PLL_EN;
    }

    return pll_reg(pll, 0) & RCC_PLLCFGR1_PLLEN;
}

/* The modulator adds the fraction only while it is on and out of its reset. */
static bool pll_is_modulated(uint32_t pll)
{
    return pll != 1 && pll_reg(pll, RCC_PLLCFGR4) & RCC_PLLCFGR4_DSMEN &&
           !(pll_reg(pll, 0) & RCC_PLLCFGR1_SSMODRST);
}

static uint64_t pll_vco_rate(uint32_t pll)
{
    uint64_t ref = pll_ref_rate(pll);
    uint32_t refdiv;
    uint64_t fbdiv;
    uint64_t frac = 0;

    if (pll == 1) {
        refdiv = get(SSC_PLL_FREQ1_FREFDIV, ssc[REG(SSC_PLL_FREQ1)]);
        fbdiv = get(SSC_PLL_FREQ1_FBDIV, ssc[REG(SSC_PLL_FREQ1)]);
    } else {
        refdiv = get(RCC_PLLCFGR2_FREFDIV, pll_reg(pll, RCC_PLLCFGR2));
        fbdiv = get(RCC_PLLCFGR2_FBDIV, pll_reg(pll, RCC_PLLCFGR2));
        if (pll_is_modulated(pll)) {
            frac = get(RCC_PLLCFGR3_FRACIN, pll_reg(pll, RCC_PLLCFGR3));
        }
    }

    return refdiv ? (ref * fbdiv + (ref * frac >> 24)) / refdiv : 0;
}

static uint64_t pll_rate(uint32_t pll)
{
    uint32_t div;

    if (pll == 1) {
        div = get(SSC_PLL_FREQ2_POSTDIV1, ssc[REG(SSC_PLL_FREQ2)]) *
              get(SSC_PLL_FREQ2_POSTDIV2, ssc[REG(SSC_PLL_FREQ2)]);
    } else {
        if (!(pll_reg(pll, RCC_PLLCFGR4) & RCC_PLLCFGR4_FOUTPOSTDIVEN)) {
            return 0;
        }
        if (pll_reg(pll, RCC_PLLCFGR4) & RCC_PLLCFGR4_BYPASS) {
            return pll_ref_rate(pll);
        }
        div = get(RCC_PLLCFGR6_POSTDIV1, pll_reg(pll, RCC_PLLCFGR6)) *
              get(RCC_PLLCFGR7_POSTDIV2, pll_reg(pll, RCC_PLLCFGR7));
    }

    return pll_is_on(pll) && div ? pll_vco_rate(pll) / div : 0;
}

static uint64_t source_rate(uint32_t sel)
{
    switch (sel) {
    case 5:
    case 8:
        return hsi_rate();
    case 6:
    case 9:
        return hse_rate();
    case 7:
    case 10:
        return msi_rate();
    case 11:
        return (uint64_t)*ckc_clock_table[CKC_SPDIFRX_SYMB].src.external_rate;
    case 12:
        return (uint64_t)*ckc_clock_table[CKC_AUDIOCLK].src.external_rate;
    case 13:
        return lsi_rate();
    case 14:
        return lse_rate();
    default:
        return sel < 5 ? pll_rate(sel + 4) : 0;
    }
}

static bool channel_is_on(uint32_t x)
{
    return rcc_reg(RCC_XBAR_CFGR(x)) & RCC_XBARCFGR_EN &&
           rcc_reg(RCC_FINDIV_CFGR(x)) & RCC_FINDIVCFGR_EN;
}

static uint64_t channel_rate(uint32_t x)
{
    uint64_t src = source_rate(get(RCC_XBARCFGR_SEL, rcc_reg(RCC_XBAR_CFGR(x))));

    return src / (get(RCC_PREDIVCFGR_DIV, rcc_reg(RCC_PREDIV_CFGR(x))) + 1) /
           (get(RCC_FINDIVCFGR_DIV, rcc_reg(RCC_FINDIV_CFGR(x))) + 1);
}

static uint64_t cpu1_rate(void)
{
    uint32_t req = ssc[REG(SSC_CHGCLKREQ)];

    if (!(req & SSC_CHGCLKREQ_REQ)) {
        return ssc[REG(SSC_PLL_EN)] & SSC_PLL_EN_NRESET_SWPLL ? pll_rate(1) : 0;
    }

    return channel_is_on(63) ? channel_rate(63) / (req & SSC_CHGCLKREQ_DIVSEL ? 1 : 2) : 0;
}

/* Checks after a write */

static void check_plls(void)
{
    uint64_t vco;
    uint32_t pll;

    for (pll = 1; pll < NUM_PLLS; pll++) {
        vco = pll_vco_rate(pll);
        if (pll_is_on(pll) && (vco < 800000000 || vco > 3200000000)) {
            ckc_sim_report_fault("PLL VCO outside 800 to 3200 MHz");
        }
        if (pll_is_on(pll) && pll_ref_rate(pll) < (pll_is_modulated(pll) ? 10000000U : 5000000U)) {
            ckc_sim_report_fault("PLL reference clock too slow or off");
        }
    }
}

/* After a reset some channels run above their limit, on the HSI. They may not get faster. */
static void check_channels(void)
{
    uint64_t rate;
    uint32_t x;

    for (x = 0; x < CKC_NUM_CHANNELS; x++) {
        rate = channel_is_on(x) ? channel_rate(x) : 0;
        if (rate > channel_max[x] * 1000000ULL && rate > channel_rates[x]) {
            ckc_sim_report_fault("channel above its limit");
        }
        if (channel_is_on(x) && !rate) {
            ckc_sim_report_fault("channel without a clock");
        }
        channel_rates[x] = rate;
    }

    if (!channel_is_on(0)) {
        ckc_sim_report_fault("the RCC has no clock");
    }
    if (channel_rate(0) / (get(RCC_LSMCUDIVR_DIV, rcc_reg(RCC_LSMCUDIVR)) + 1) > LS_MCU_MAX) {
        ckc_sim_report_fault("ck_icn_ls_mcu above its limit");
    }
}

static void check_cpu1(void)
{
    uint64_t rate = cpu1_rate();

    if (!rate) {
        ckc_sim_report_fault("CPU1 has no clock");
    }
    if (rate > CKC_CPU1_MAX_RATE) {
        ckc_sim_report_fault("CPU1 above its limit");
    }
}

static void check_rtc(void)
{
    if (get(RCC_BDCR_RTCSRC, rcc_reg(RCC_BDCR)) == 3 &&
        hse_rate() / (get(RCC_RTCDIVR_RTCDIV, rcc_reg(RCC_RTCDIVR)) + 1) >= RTC_MAX) {
        ckc_sim_report_fault("RTC clock above its limit");
    }
}

/* PLLs of the RCC */

static void check_pll_start(uint32_t pll)
{
    uint32_t cfgr3 = pll_reg(pll, RCC_PLLCFGR3);
    uint32_t dsm = pll_reg(pll, RCC_PLLCFGR4) & RCC_PLLCFGR4_DSMEN;
    uint32_t frac = get(RCC_PLLCFGR3_FRACIN, cfgr3);
    uint32_t fbdiv = get(RCC_PLLCFGR2_FBDIV, pll_reg(pll, RCC_PLLCFGR2));
    uint32_t refdiv = get(RCC_PLLCFGR2_FREFDIV, pll_reg(pll, RCC_PLLCFGR2));
    uint64_t pfd;

    if (!refdiv) {
        ckc_sim_report_fault("PLL without a reference divider");
        return;
    }
    if (!(pll_reg(pll, 0) & RCC_PLLCFGR1_SSMODRST)) {
        ckc_sim_report_fault("PLL started with its modulator out of the reset");
    }
    if (frac ? fbdiv < 20 || fbdiv > 320 : fbdiv < 16 || fbdiv > 640) {
        ckc_sim_report_fault("PLL feedback divider outside its limits");
    }
    if (cfgr3 & RCC_PLLCFGR3_SSCGDIS) {
        if (!frac != !dsm || !frac != !(cfgr3 & RCC_PLLCFGR3_DACEN)) {
            ckc_sim_report_fault("PLL modulator does not fit the fraction");
        }
        return;
    }

    if (frac || !dsm || !(cfgr3 & RCC_PLLCFGR3_DACEN)) {
        ckc_sim_report_fault("PLL modulator does not fit the spread spectrum");
    }
    pfd = pll_ref_rate(pll) / refdiv;
    if (pfd * 200 > (pfd < 50000000 ? pfd : 50000000) * 128 *
                        get(RCC_PLLCFGR5_DIVVAL, pll_reg(pll, RCC_PLLCFGR5))) {
        ckc_sim_report_fault("PLL modulation too fast");
    }
}

/* PLL that owns the register, or 0 */
static uint32_t find_pll(uint32_t offset)
{
    uint32_t pll;

    for (pll = 2; pll < NUM_PLLS; pll++) {
        if (offset - RCC_PLL_CFGR1(pll) < 0x20) {
            return pll;
        }
    }

    return 0;
}

static void write_pll(uint32_t pll, uint32_t offset, uint32_t val)
{
    uint32_t old = rcc_reg(offset);
    uint32_t part = offset - RCC_PLL_CFGR1(pll);

    if (part == 0) {
        val &= RCC_PLLCFGR1_PLLEN | RCC_PLLCFGR1_SSMODRST;
        rcc[REG(offset)] = val;
        if (val & ~old & RCC_PLLCFGR1_PLLEN) {
            check_pll_start(pll);
        }
        return;
    }

    if (pll_is_on(pll) && old != val &&
        !(part == RCC_PLLCFGR3 && !((old ^ val) & ~RCC_PLLCFGR3_FRACIN) &&
          pll_is_modulated(pll))) {
        ckc_sim_report_fault("PLL changed while it is on");
    }
    rcc[REG(offset)] = val;
}

static uint32_t read_pll_cfgr1(uint32_t pll)
{
    uint32_t val = pll_reg(pll, 0);

    if (pll_ref_rate(pll)) {
        val |= RCC_PLLCFGR1_CKREFST;
        if (val & RCC_PLLCFGR1_PLLEN) {
            val |= RCC_PLLCFGR1_PLLRDY;
        }
    }

    return val;
}

static void write_muxsel(uint32_t val)
{
    uint64_t old[NUM_PLLS];
    uint32_t pll;

    for (pll = 1; pll < NUM_PLLS; pll++) {
        old[pll] = pll_ref_rate(pll);
    }
    rcc[REG(RCC_MUXSELCFGR)] = val;
    for (pll = 1; pll < NUM_PLLS; pll++) {
        if (pll_is_on(pll) && pll_ref_rate(pll) != old[pll]) {
            ckc_sim_report_fault("reference clock changed while the PLL is on");
        }
    }
}

/* Other registers of the RCC */

static void write_bdcr(uint32_t val)
{
    uint32_t old = rcc_reg(RCC_BDCR);

    if (backup_is_protected) {
        return;
    }
    if ((old ^ val) & RCC_BDCR_RTCSRC && old & RCC_BDCR_RTCSRC) {
        ckc_sim_report_fault("second change of the RTC source");
        val = (val & ~RCC_BDCR_RTCSRC) | (old & RCC_BDCR_RTCSRC);
    }
    rcc[REG(RCC_BDCR)] = val & ~(RCC_BDCR_LSERDY | RCC_BDCR_LSIRDY);
}

static void write_xbar(uint32_t x, uint32_t val)
{
    uint32_t offset = RCC_XBAR_CFGR(x);
    uint32_t sel = get(RCC_XBARCFGR_SEL, val);

    if (!(channel_sources[x] >> sel & 1)) {
        ckc_sim_report_fault("source that the channel does not accept");
    }
    if (!(val & RCC_XBARCFGR_EN)) {
        ckc_sim_report_fault("channel switched off before its dividers");
    }
    rcc[REG(offset)] = val & ~RCC_XBARCFGR_STS;
}

static void write_prediv(uint32_t offset, uint32_t val)
{
    if (val != 0 && val != 1 && val != 3 && val != 0x3FF) {
        ckc_sim_report_fault("reserved value of a first divider");
    }
    rcc[REG(offset)] = val;
}

static void write_rcc(uint32_t offset, uint32_t val)
{
    uint32_t pll = find_pll(offset);

    if (pll) {
        write_pll(pll, offset, val);
        return;
    }
    if (offset >= RCC_XBAR_CFGR(0) && offset <= RCC_XBAR_CFGR(63)) {
        write_xbar((offset - RCC_XBAR_CFGR(0)) / 4, val);
        return;
    }
    if (offset >= RCC_PREDIV_CFGR(0) && offset <= RCC_PREDIV_CFGR(63)) {
        write_prediv(offset, val);
        return;
    }

    switch (offset) {
    case RCC_OCENSETR:
        rcc[REG(RCC_OCENSETR)] |= val & OCEN_ALL;
        break;
    case RCC_OCENCLRR:
        rcc[REG(RCC_OCENSETR)] &= ~(val & OCEN_ALL & ~OCEN_HSECSS);
        break;
    case RCC_BDCR:
        write_bdcr(val);
        break;
    case RCC_D3DCR:
        rcc[REG(offset)] = val & ~RCC_D3DCR_MSIRDY;
        break;
    case RCC_MUXSELCFGR:
        write_muxsel(val);
        break;
    case RCC_RTCDIVR:
        if (rcc_reg(offset) != val && rcc_reg(RCC_BDCR) & RCC_BDCR_RTCSRC) {
            ckc_sim_report_fault("RTC divider changed after its source");
        }
        rcc[REG(offset)] = val;
        break;
    case RCC_APB1DIVR:
    case RCC_APB2DIVR:
    case RCC_APB3DIVR:
    case RCC_APB4DIVR:
    case RCC_APBDBGDIVR:
        if (get(RCC_APBDIVR_DIV, val) > 4) {
            ckc_sim_report_fault("reserved value of an APB divider");
        }
        rcc[REG(offset)] = val & ~RCC_DIVR_RDY;
        break;
    case RCC_TIMG1PRER:
    case RCC_TIMG2PRER:
    case RCC_LSMCUDIVR:
        rcc[REG(offset)] = val & ~RCC_DIVR_RDY;
        break;
    case RCC_OCRDYR:
    case RCC_PREDIV_SR(0):
    case RCC_PREDIV_SR(32):
    case RCC_FINDIV_SR(0):
    case RCC_FINDIV_SR(32):
        break; /* read-only */
    default:
        rcc[REG(offset)] = val;
        break;
    }
}

static uint32_t read_rcc(uint32_t offset)
{
    uint32_t pll = find_pll(offset);

    if (pll && offset == RCC_PLL_CFGR1(pll)) {
        return read_pll_cfgr1(pll);
    }

    switch (offset) {
    case RCC_OCENCLRR:
        return rcc_reg(RCC_OCENSETR);
    case RCC_OCRDYR:
        return (hsi_rate() ? RCC_OCRDYR_HSIRDY : 0) | (hse_rate() ? RCC_OCRDYR_HSERDY : 0);
    case RCC_BDCR:
        return rcc_reg(offset) | (lse_rate() ? RCC_BDCR_LSERDY : 0) |
               (lsi_rate() ? RCC_BDCR_LSIRDY : 0);
    case RCC_D3DCR:
        return rcc_reg(offset) | (msi_rate() ? RCC_D3DCR_MSIRDY : 0);
    case RCC_APB1DIVR:
    case RCC_APB2DIVR:
    case RCC_APB3DIVR:
    case RCC_APB4DIVR:
    case RCC_APBDBGDIVR:
    case RCC_TIMG1PRER:
    case RCC_TIMG2PRER:
    case RCC_LSMCUDIVR:
        return rcc_reg(offset) | RCC_DIVR_RDY;
    default:
        return rcc_reg(offset);
    }
}

/* SSC */

/* A clock switch acknowledges only when the new clock runs. */
static uint32_t read_ssc(uint32_t offset)
{
    uint32_t val = ssc[REG(offset)];

    if (offset == SSC_PLL_EN && val & SSC_PLL_EN_PLL_EN && pll_ref_rate(1)) {
        val |= SSC_PLL_EN_LOCKP;
    }
    if (offset == SSC_CHGCLKREQ) {
        val |= val & SSC_CHGCLKREQ_DIVSEL ? SSC_CHGCLKREQ_DIVSELACK : 0;
        val |= val & SSC_CHGCLKREQ_REQ || !cpu1_rate() ? SSC_CHGCLKREQ_ACK : 0;
    }

    return val;
}

/* Each register has four addresses: write, set, clear and toggle. */
static void write_ssc(uint32_t offset, uint32_t val)
{
    uint32_t reg = offset & ~0xFU;
    uint32_t old = ssc[REG(reg)];
    uint32_t swpll = SSC_PLL_EN_NRESET_SWPLL | SSC_PLL_EN_PLL_EN;

    switch (offset & 0xFU) {
    case 4:
        val = old | val;
        break;
    case 8:
        val = old & ~val;
        break;
    case 12:
        val = old ^ val;
        break;
    default:
        break;
    }

    if ((reg == SSC_PLL_FREQ1 || reg == SSC_PLL_FREQ2) && old != val && pll_is_on(1)) {
        ckc_sim_report_fault("PLL1 changed while it is on");
    }
    if (reg == SSC_PLL_EN) {
        val &= ~SSC_PLL_EN_LOCKP;
        if (val & ~old & SSC_PLL_EN_PLL_EN && val & SSC_PLL_EN_NRESET_SWPLL) {
            ckc_sim_report_fault("PLL1 started without a reset of the clock switch");
        }
        if ((old & swpll) == swpll && !(val & SSC_PLL_EN_PLL_EN)) {
            ckc_sim_report_fault("PLL1 stopped without a reset of the clock switch");
        }
    }
    if (reg == SSC_CHGCLKREQ) {
        val &= SSC_CHGCLKREQ_REQ | SSC_CHGCLKREQ_DIVSEL;
    }
    ssc[REG(reg)] = val;
}

/* What ckc_sim_mmio.c calls */

bool ckc_sim_model_has_block(enum ckc_sfr_block_id block_id)
{
    (void)block_id;

    return true;
}

static void reset_rcc(void)
{
    uint32_t offset;
    uint32_t i;

    memset(rcc, 0, sizeof(rcc));
    for (i = 0; i < sizeof(sleep_ranges) / sizeof(sleep_ranges[0]); i++) {
        for (offset = sleep_ranges[i][0]; offset <= sleep_ranges[i][1]; offset += 4) {
            rcc[REG(offset)] = 0x4;
        }
    }
    for (i = 0; i < sizeof(reset_values) / sizeof(reset_values[0]); i++) {
        rcc[REG(reset_values[i].offset)] = reset_values[i].value;
    }
    for (i = 2; i < NUM_PLLS; i++) {
        rcc[REG(RCC_PLL_CFGR1(i))] = RCC_PLLCFGR1_SSMODRST;
        rcc[REG(RCC_PLL_CFGR1(i) + RCC_PLLCFGR3)] = RCC_PLLCFGR3_SSCGDIS;
    }
    rcc[REG(RCC_PLL_CFGR1(3) + RCC_PLLCFGR4)] = RCC_PLLCFGR4_BYPASS | RCC_PLLCFGR4_FOUTPOSTDIVEN;
    for (i = 0; i < CKC_NUM_CHANNELS; i++) {
        rcc[REG(RCC_XBAR_CFGR(i))] = 0x45;
        rcc[REG(RCC_FINDIV_CFGR(i))] = 0x40;
        channel_rates[i] = 64000000;
    }
    backup_is_protected = false;
}

void ckc_sim_model_reset(enum ckc_sfr_block_id block_id, uint32_t *regs)
{
    (void)regs;

    if (block_id == RCC__SFR) {
        reset_rcc();
        return;
    }

    memset(ssc, 0, sizeof(ssc));
    ssc[REG(SSC_CHGCLKREQ)] = SSC_CHGCLKREQ_REQ | SSC_CHGCLKREQ_DIVSEL;
    ssc[REG(SSC_PLL_EN)] = SSC_PLL_EN_NRESET_SWPLL;
}

uint32_t ckc_sim_model_read(enum ckc_sfr_block_id block_id, uint32_t *regs, uint32_t offset)
{
    (void)regs;

    return block_id == RCC__SFR ? read_rcc(offset) : read_ssc(offset & ~0xFU);
}

void ckc_sim_model_write(enum ckc_sfr_block_id block_id, uint32_t *regs, uint32_t offset,
                         uint32_t val)
{
    (void)regs;

    if (block_id == RCC__SFR) {
        write_rcc(offset, val);
    } else {
        write_ssc(offset, val);
    }

    check_plls();
    check_channels();
    check_cpu1();
    check_rtc();
}
