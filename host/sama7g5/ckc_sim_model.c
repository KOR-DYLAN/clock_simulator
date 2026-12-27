// SPDX-License-Identifier: BSD-3-Clause
/*
 * SAMA7G5 PMC as the driver sees it.
 *
 * Holds the state behind the indexed registers, answers status reads and checks after every write
 * that the clocks stay within the limits of the data sheet. The rates are calculated here a second
 * time, from the registers alone, so that a mistake of the driver does not hide itself.
 */

#include <string.h>

#include "ckc_sim_model.h"
#include "ckc_clock.h"
#include "ckc_target_offset.h"

#define NUM_PLLS 7U
#define NUM_MCKS 5U /* index 0 is not used */
#define NUM_PIDS 128U
#define NUM_PCKS 8U

#define REG(offset) ((offset) / 4U)

#define FCLK_MAX 1000000000ULL
#define MCK0_MAX 200000000ULL

#define PMC_CSR0  0x00A0U
#define PMC_GCSR0 0x00C0U

struct pll_state {
    uint32_t ctrl0;
    uint32_t ctrl1;
    uint32_t ssr;
    uint32_t acr;
};

static struct pll_state plls[NUM_PLLS];
static struct pll_state pll_window;
static uint32_t mcks[NUM_MCKS];
static uint32_t periphs[NUM_PIDS];

static const uint64_t pll_max[NUM_PLLS] = {
    1000000000, 416000000, 533000000, 266000000, 208000000, 200000000, 125000000,
};

static const uint64_t mck_max[NUM_MCKS] = { 0, 200000000, 533000000, 266000000, 400000000 };

/* Sources each MCKx accepts, as a mask of CSS values */
static const uint32_t mck_sources[NUM_MCKS] = { 0, 0x2D, 0, 0xED, 0x2D };

/* PIDs with a bus clock and with a generic clock, as the bits of PMC_CSRx and PMC_GCSRx */
static const uint32_t bus_pids[] = { 0x5BE80800, 0xF79BFFE7, 0xFFFFEFF7, 0x00000707 };
static const uint32_t gclk_pids[] = { 0x64000000, 0xE67BFFC2, 0x0937CFF7, 0 };

/* TCPCA and TCPCB have a generic clock without a status bit. */
static const uint32_t gclk_hidden_pids[] = { 0, 0, 0xC0000000, 0 };

static bool pid_is_in(const uint32_t *masks, uint32_t pid)
{
    return masks[pid / 32] >> (pid % 32) & 1;
}

static uint32_t get(uint32_t mask, uint32_t reg)
{
    return (reg & mask) / (mask & (~mask + 1));
}

/* Rates; 0 for a clock that does not run */

static uint64_t main_xtal_rate(const uint32_t *regs)
{
    return regs[REG(CKGR_MOR)] & CKGR_MOR_MOSCXTEN
               ? (uint64_t)*ckc_clock_table[CKC_MAIN_XTAL].src.external_rate
               : 0;
}

static uint64_t mainck_rate(const uint32_t *regs)
{
    if (regs[REG(CKGR_MOR)] & CKGR_MOR_MOSCSEL) {
        return main_xtal_rate(regs);
    }

    return regs[REG(CKGR_MOR)] & CKGR_MOR_MOSCRCEN ? 12000000 : 0;
}

static uint64_t pll_core_rate(const uint32_t *regs, uint32_t id)
{
    uint64_t ref = id < 5 ? mainck_rate(regs) : main_xtal_rate(regs);
    uint32_t ctrl1 = plls[id].ctrl1;

    if (!(plls[id].ctrl0 & PMC_PLL_CTRL0_ENPLL)) {
        return 0;
    }

    return ref * (get(PMC_PLL_CTRL1_MUL, ctrl1) + 1) +
           (ref * get(PMC_PLL_CTRL1_FRACR, ctrl1) >> 22);
}

static uint64_t pll_rate(const uint32_t *regs, uint32_t id)
{
    uint32_t div = get(PMC_PLL_CTRL0_DIVPMC, plls[id].ctrl0) + 1;

    if (div == 1 && !(plls[id].ctrl0 & PMC_PLL_CTRL0_ENPLLCK)) {
        return 0;
    }

    return pll_core_rate(regs, id) / div;
}

static uint32_t pres_div(uint32_t code)
{
    return code == 7 ? 3 : 1U << code;
}

static uint64_t fclk_rate(const uint32_t *regs)
{
    uint32_t ckr = regs[REG(PMC_CPU_CKR)];
    uint64_t rate;

    switch (get(PMC_CPU_CKR_CSS, ckr)) {
    case 0:
        rate = 32000;
        break;
    case 1:
        rate = mainck_rate(regs);
        break;
    case 2:
        rate = pll_rate(regs, 0);
        break;
    default:
        rate = pll_rate(regs, 1);
        break;
    }

    return rate / pres_div(get(PMC_CPU_CKR_PRES, ckr));
}

static uint64_t mck0_rate(const uint32_t *regs)
{
    static const uint32_t mdiv[] = { 1, 2, 4, 3, 5, 1, 1, 1 };

    return fclk_rate(regs) / mdiv[get(PMC_CPU_CKR_MDIV, regs[REG(PMC_CPU_CKR)])];
}

/* Source for a CSS value of PMC_MCR, PMC_PCKx and PMC_PCR */
static uint64_t css_rate(const uint32_t *regs, uint32_t css)
{
    switch (css) {
    case 0:
        return 32000;
    case 1:
        return 32768;
    case 2:
        return mainck_rate(regs);
    case 3:
        return mck0_rate(regs);
    case 5:
    case 6:
    case 7:
    case 8:
    case 9:
    case 10:
        return pll_rate(regs, css - 4);
    default:
        return 0;
    }
}

static uint64_t mck_rate(const uint32_t *regs, uint32_t id)
{
    return css_rate(regs, get(PMC_MCR_CSS, mcks[id])) / pres_div(get(PMC_MCR_DIV, mcks[id]));
}

/* Checks after a write */
static void check_rates(const uint32_t *regs)
{
    uint64_t rate;
    uint32_t id;

    for (id = 0; id < NUM_PLLS; id++) {
        rate = pll_core_rate(regs, id);
        if (rate && (rate < 600000000 || rate > 1200000000)) {
            ckc_sim_report_fault("PLL core outside 600 to 1200 MHz");
        }
        if (pll_rate(regs, id) > pll_max[id]) {
            ckc_sim_report_fault("PLL output above its limit");
        }
        if ((plls[id].ctrl0 & PMC_PLL_CTRL0_DIVIO || plls[id].ctrl0 & PMC_PLL_CTRL0_ENIOPLLCK) &&
            (id != 5 || rate / (get(PMC_PLL_CTRL0_DIVIO, plls[id].ctrl0) + 1) > 100000000)) {
            ckc_sim_report_fault("PLL pin output above its limit");
        }
    }

    if (!fclk_rate(regs)) {
        ckc_sim_report_fault("the CPU has no clock");
    }
    if (fclk_rate(regs) > FCLK_MAX) {
        ckc_sim_report_fault("FCLK above its limit");
    }
    if (mck0_rate(regs) > MCK0_MAX) {
        ckc_sim_report_fault("MCK0 above its limit");
    }
    for (id = 1; id < NUM_MCKS; id++) {
        if (mcks[id] & PMC_MCR_EN && mck_rate(regs, id) > mck_max[id]) {
            ckc_sim_report_fault("MCKx above its limit");
        }
    }
}

/* PLL window */

static bool any_pll_is_on(void)
{
    uint32_t id;

    for (id = 0; id < NUM_PLLS; id++) {
        if (plls[id].ctrl0 & PMC_PLL_CTRL0_ENPLL) {
            return true;
        }
    }

    return false;
}

static void update_pll(struct pll_state *pll)
{
    bool was_on = pll->ctrl0 & PMC_PLL_CTRL0_ENPLL;
    bool is_on = pll_window.ctrl0 & PMC_PLL_CTRL0_ENPLL;

    if (pll->ssr & PMC_PLL_SSR_ENSPREAD &&
        ((pll->ctrl1 ^ pll_window.ctrl1) || (pll->ctrl0 ^ pll_window.ctrl0))) {
        ckc_sim_report_fault("PLL changed with the spread spectrum on");
    }
    if (pll_window.ssr & PMC_PLL_SSR_ENSPREAD) {
        if (!was_on || !is_on) {
            ckc_sim_report_fault("spread spectrum on a PLL that is not locked");
        }
        if (64ULL * get(PMC_PLL_SSR_STEP, pll_window.ssr) *
                get(PMC_PLL_SSR_NSTEP, pll_window.ssr) >
            get(PMC_PLL_CTRL1_FRACR, pll_window.ctrl1)) {
            ckc_sim_report_fault("spread spectrum below fraction 0");
        }
    }
    if (was_on && !is_on && pll->ctrl0 & PMC_PLL_CTRL0_ENPLLCK) {
        ckc_sim_report_fault("PLL off before its output");
    }
    if (!was_on && is_on && pll->ctrl1 != pll_window.ctrl1) {
        ckc_sim_report_fault("PLL on in the same update as its ratio");
    }
    if (is_on && pll_window.acr != 0x00070010) {
        ckc_sim_report_fault("PMC_PLL_ACR without the recommended value");
    }

    *pll = pll_window;
}

static void write_updt(uint32_t *regs, uint32_t val)
{
    uint32_t old = regs[REG(PMC_PLL_UPDT)];
    uint32_t id = get(PMC_PLL_UPDT_ID, val);

    if (id >= NUM_PLLS) {
        ckc_sim_report_fault("unknown PLL ID");
        return;
    }
    if ((old ^ val) & PMC_PLL_UPDT_STUPTIM && any_pll_is_on()) {
        ckc_sim_report_fault("PLL start-up time changed while a PLL is on");
        val = (val & ~PMC_PLL_UPDT_STUPTIM) | (old & PMC_PLL_UPDT_STUPTIM);
    }

    /* 50 us in cycles of a slow RC of up to 35 kHz */
    if (get(PMC_PLL_UPDT_STUPTIM, val) < 2) {
        ckc_sim_report_fault("PLL start-up time too short");
    }

    if (!(val & PMC_PLL_UPDT_UPDATE)) {
        pll_window = plls[id];
    } else if (id == get(PMC_PLL_UPDT_ID, old)) {
        update_pll(&plls[id]);
    } else {
        ckc_sim_report_fault("PLL update with another ID");
        return;
    }
    regs[REG(PMC_PLL_UPDT)] = val & ~PMC_PLL_UPDT_UPDATE;
}

/* A running PLL locks at once if it has an input. */
static uint32_t read_lock(const uint32_t *regs)
{
    uint32_t lock = 0;
    uint32_t id;

    for (id = 0; id < NUM_PLLS; id++) {
        if (pll_core_rate(regs, id)) {
            lock |= PMC_PLL_ISR0_LOCK(id);
        }
    }

    return lock;
}

/* Other registers */

static void write_mor(uint32_t *regs, uint32_t val)
{
    uint32_t old = regs[REG(CKGR_MOR)];

    if (get(CKGR_MOR_KEY, val) != 0x37) {
        ckc_sim_report_fault("CKGR_MOR without the key");
        return;
    }
    val &= ~(CKGR_MOR_KEY | CKGR_MOR_ULP1 | CKGR_MOR_ULP2);

    if ((old ^ val) & CKGR_MOR_MOSCXTEN && !(val & CKGR_MOR_MOSCXTEN) && old & CKGR_MOR_CFDEN) {
        ckc_sim_report_fault("main crystal off while its failure detector is on");
    }
    if (val & CKGR_MOR_MOSCXTEN && !(old & CKGR_MOR_MOSCXTEN) && !(val & CKGR_MOR_MOSCXTST)) {
        ckc_sim_report_fault("main crystal without a start-up time");
    }
    regs[REG(CKGR_MOR)] = val;
    if (!mainck_rate(regs)) {
        ckc_sim_report_fault("MAINCK from an oscillator that is off");
    }
}

static void write_cpu_ckr(uint32_t *regs, uint32_t val)
{
    uint32_t diff = regs[REG(PMC_CPU_CKR)] ^ val;

    if (((diff & PMC_CPU_CKR_CSS) != 0) + ((diff & PMC_CPU_CKR_PRES) != 0) +
            ((diff & PMC_CPU_CKR_MDIV) != 0) >
        1) {
        ckc_sim_report_fault("more than one field of PMC_CPU_CKR changed");
    }
    if (get(PMC_CPU_CKR_MDIV, val) > 4) {
        ckc_sim_report_fault("reserved value of MDIV");
    }
    regs[REG(PMC_CPU_CKR)] = val;
}

static void write_mcr(uint32_t *regs, uint32_t val)
{
    uint32_t id = get(PMC_MCR_ID, val);

    if (!id || id >= NUM_MCKS || !mck_sources[id]) {
        ckc_sim_report_fault("MCKx that software cannot control");
        return;
    }
    if (val & PMC_MCR_CMD) {
        if (!(mck_sources[id] >> get(PMC_MCR_CSS, val) & 1)) {
            ckc_sim_report_fault("reserved source of MCKx");
        }
        mcks[id] = val & (PMC_MCR_EN | PMC_MCR_CSS | PMC_MCR_DIV);
    }
    regs[REG(PMC_MCR)] = id;
}

static void write_pcr(uint32_t *regs, uint32_t val)
{
    uint32_t pid = get(PMC_PCR_PID, val);
    uint32_t old = periphs[pid];

    regs[REG(PMC_PCR)] = pid;
    if (!(val & PMC_PCR_CMD)) {
        return;
    }

    if (val & PMC_PCR_EN && !pid_is_in(bus_pids, pid)) {
        ckc_sim_report_fault("PID without a bus clock");
    }
    if (val & PMC_PCR_GCLKEN && !pid_is_in(gclk_pids, pid) && !pid_is_in(gclk_hidden_pids, pid)) {
        ckc_sim_report_fault("PID without a generic clock");
    }
    if (old & PMC_PCR_GCLKEN && val & PMC_PCR_GCLKEN &&
        (old ^ val) & (PMC_PCR_GCLKCSS | PMC_PCR_GCLKDIV)) {
        ckc_sim_report_fault("generic clock changed while it is on");
    }
    periphs[pid] = val & (PMC_PCR_EN | PMC_PCR_GCLKEN | PMC_PCR_GCLKCSS | PMC_PCR_GCLKDIV);
}

static uint32_t read_pid_status(uint32_t word, const uint32_t *pids, uint32_t mask)
{
    uint32_t status = 0;
    uint32_t bit;

    for (bit = 0; bit < 32; bit++) {
        if (periphs[word * 32 + bit] & mask) {
            status |= 1U << bit;
        }
    }

    return status & pids[word];
}

/* A clock is ready when its source runs. */
static uint32_t read_sr(const uint32_t *regs)
{
    uint32_t mor = regs[REG(CKGR_MOR)];
    uint32_t sr = PMC_SR_GCLKRDY | PMC_SR_MCKXRDY;
    uint32_t i;

    if (main_xtal_rate(regs)) {
        sr |= PMC_SR_MOSCXTS;
    }
    if (mor & CKGR_MOR_MOSCRCEN) {
        sr |= PMC_SR_MOSCRCS;
    }
    if (mainck_rate(regs)) {
        sr |= PMC_SR_MOSCSELS;
    }
    if (fclk_rate(regs)) {
        sr |= PMC_SR_MCKRDY;
    }
    for (i = 0; i < NUM_PCKS; i++) {
        if (regs[REG(PMC_SCSR)] & PMC_SCSR_PCK(i) &&
            css_rate(regs, get(PMC_PCK_CSS, regs[REG(PMC_PCK(i))]))) {
            sr |= PMC_SR_PCKRDY(i);
        }
    }
    for (i = 1; i < NUM_MCKS; i++) {
        if (mcks[i] & PMC_MCR_EN && !mck_rate(regs, i)) {
            sr &= ~PMC_SR_MCKXRDY;
        }
    }
    for (i = 0; i < NUM_PIDS; i++) {
        if (periphs[i] & PMC_PCR_GCLKEN && !css_rate(regs, get(PMC_PCR_GCLKCSS, periphs[i]))) {
            sr &= ~PMC_SR_GCLKRDY;
        }
    }

    return sr;
}

/* What ckc_sim_mmio.c calls */

bool ckc_sim_model_has_block(enum ckc_sfr_block_id block_id)
{
    return block_id == PMC__SFR;
}

void ckc_sim_model_reset(enum ckc_sfr_block_id block_id, uint32_t *regs)
{
    uint32_t id;

    (void)block_id;

    memset(plls, 0, sizeof(plls));
    memset(mcks, 0, sizeof(mcks));
    memset(periphs, 0, sizeof(periphs));
    for (id = 0; id < NUM_PLLS; id++) {
        plls[id].acr = 0x00000030;
    }
    pll_window = plls[0];

    regs[REG(PMC_SCSR)] = 0x00000001;
    regs[REG(PMC_PLL_UPDT)] = 0x00030000;
    regs[REG(CKGR_MOR)] = 0x00000008;
    regs[REG(PMC_CPU_CKR)] = 0x00000001;
    regs[REG(PMC_CPU_RATIO)] = 0x0000000F;
    regs[REG(0x0034U)] = 0x00000007; /* PMC_XTALF */
}

uint32_t ckc_sim_model_read(enum ckc_sfr_block_id block_id, uint32_t *regs, uint32_t offset)
{
    (void)block_id;

    switch (offset) {
    case PMC_SCER:
    case PMC_SCDR:
        return 0;
    case PMC_PLL_CTRL0:
        return pll_window.ctrl0;
    case PMC_PLL_CTRL1:
        return pll_window.ctrl1;
    case PMC_PLL_SSR:
        return pll_window.ssr;
    case PMC_PLL_ACR:
        return pll_window.acr;
    case CKGR_MOR:
        return regs[REG(CKGR_MOR)] | BIT(5); /* always reads 1 */
    case PMC_MCR:
        return regs[REG(PMC_MCR)] | mcks[regs[REG(PMC_MCR)]];
    case PMC_PCR:
        return regs[REG(PMC_PCR)] | periphs[regs[REG(PMC_PCR)]];
    case PMC_SR:
        return read_sr(regs);
    case PMC_PLL_ISR0:
        return read_lock(regs);
    default:
        break;
    }

    if (offset >= PMC_CSR0 && offset < PMC_CSR0 + 16) {
        return read_pid_status((offset - PMC_CSR0) / 4, bus_pids, PMC_PCR_EN);
    }
    if (offset >= PMC_GCSR0 && offset < PMC_GCSR0 + 16) {
        return read_pid_status((offset - PMC_GCSR0) / 4, gclk_pids, PMC_PCR_GCLKEN);
    }

    return regs[REG(offset)];
}

void ckc_sim_model_write(enum ckc_sfr_block_id block_id, uint32_t *regs, uint32_t offset,
                         uint32_t val)
{
    (void)block_id;

    switch (offset) {
    case PMC_SCER:
        regs[REG(PMC_SCSR)] |= val & 0xFF00;
        break;
    case PMC_SCDR:
        regs[REG(PMC_SCSR)] &= ~(val & 0xFF00);
        break;
    case PMC_PLL_CTRL0:
        pll_window.ctrl0 = val;
        break;
    case PMC_PLL_CTRL1:
        pll_window.ctrl1 = val;
        break;
    case PMC_PLL_SSR:
        pll_window.ssr = val;
        break;
    case PMC_PLL_ACR:
        pll_window.acr = val;
        break;
    case PMC_PLL_UPDT:
        write_updt(regs, val);
        break;
    case CKGR_MOR:
        write_mor(regs, val);
        break;
    case PMC_CPU_CKR:
        write_cpu_ckr(regs, val);
        break;
    case PMC_MCR:
        write_mcr(regs, val);
        break;
    case PMC_PCR:
        write_pcr(regs, val);
        break;
    case PMC_SCSR:
    case PMC_SR:
    case PMC_PLL_ISR0:
        break; /* read-only */
    default:
        if (offset >= PMC_PCK(0) && offset <= PMC_PCK(7) && regs[REG(offset)] != val &&
            regs[REG(PMC_SCSR)] & PMC_SCSR_PCK((offset - PMC_PCK(0)) / 4)) {
            ckc_sim_report_fault("clock output changed while it is on");
        }
        regs[REG(offset)] = val;
        break;
    }

    check_rates(regs);
}
