// SPDX-License-Identifier: BSD-3-Clause
/*
 * STM32MP23/25 register dump of the tool API.
 *
 * Register writes that bring a clock chain from its power-on state to its current setting, and
 * their text decoding. Every clock of the chain is switched on, except for a PLL that is off.
 * Between two writes the hardware has to report the clock as ready.
 */

#include <string.h>

#include "ckc_bitfield.h"
#include "ckc_clock.h"
#include "ckc_host_mmio.h"
#include "ckc_mmio.h"
#include "ckc_target.h"
#include "ckc_target_ctrl.h"
#include "ckc_target_offset.h"
#include "ckc_tool_internal.h"
#include "ckc_tool_regs.h"

/* gate, select, timers, LS_MCU, HS_MCU, PLL, reference, crystal; with headroom */
#define CKC_DUMP_CHAIN_MAX 10U

struct ckc_dump_ctx {
    struct ckc_tool_reg_write *writes;
    uint32_t capacity;
    uint32_t count;
    enum ckc_mmio_path path;
    enum ckc_node_id node_id; /* clock the writes belong to */
};

/* The node and its active ancestors, leaf first */
static int ckc_dump_collect_chain(enum ckc_node_id node_id, enum ckc_node_id *chain,
                                  uint32_t *depth)
{
    const struct ckc_clock *clk;

    for (*depth = 0;;) {
        clk = ckc_clock_get(node_id);
        if (!clk) {
            return -ENOENT;
        }
        if (*depth == CKC_DUMP_CHAIN_MAX) {
            return -ERANGE;
        }
        chain[(*depth)++] = node_id;

        if (!clk->num_parents) {
            return 0;
        }
        if (ckc_target_get_parent(node_id, &node_id)) {
            return -ENODEV;
        }
    }
}

static uint32_t ckc_dump_read(enum ckc_sfr_block_id block_id, uint32_t offset)
{
    return ckc_mmio_read32(ckc_mmio_get_base(block_id) + offset);
}

/* Names of the channel registers: "RCC_XBAR0CFGR" and so on */
#define CKC_NAMES_8(_stage, _tens, _a, _b, _c, _d, _e, _f, _g, _h) \
    "RCC_" _stage #_tens #_a "CFGR", "RCC_" _stage #_tens #_b "CFGR", \
    "RCC_" _stage #_tens #_c "CFGR", "RCC_" _stage #_tens #_d "CFGR", \
    "RCC_" _stage #_tens #_e "CFGR", "RCC_" _stage #_tens #_f "CFGR", \
    "RCC_" _stage #_tens #_g "CFGR", "RCC_" _stage #_tens #_h "CFGR"

#define CKC_NAMES_10(_stage, _tens) \
    CKC_NAMES_8(_stage, _tens, 0, 1, 2, 3, 4, 5, 6, 7), \
    "RCC_" _stage #_tens "8CFGR", "RCC_" _stage #_tens "9CFGR"

#define CKC_NAMES_64(_stage) \
    CKC_NAMES_10(_stage, ), CKC_NAMES_10(_stage, 1), CKC_NAMES_10(_stage, 2), \
    CKC_NAMES_10(_stage, 3), CKC_NAMES_10(_stage, 4), CKC_NAMES_10(_stage, 5), \
    "RCC_" _stage "60CFGR", "RCC_" _stage "61CFGR", "RCC_" _stage "62CFGR", "RCC_" _stage "63CFGR"

static const struct ckc_dump_channel_regs {
    uint16_t offset;
    const char *names[CKC_NUM_CHANNELS];
} ckc_dump_channel_regs[] = {
    { RCC_XBAR_CFGR(0), { CKC_NAMES_64("XBAR") } },
    { RCC_PREDIV_CFGR(0), { CKC_NAMES_64("PREDIV") } },
    { RCC_FINDIV_CFGR(0), { CKC_NAMES_64("FINDIV") } },
};

static const char *ckc_dump_ssc_reg_name(uint32_t offset)
{
    switch (offset) {
    case SSC_CHGCLKREQ:
        return "CA35SS_SSC_CHGCLKREQ";
    case SSC_PLL_FREQ1:
        return "CA35SS_SSC_PLL_FREQ1";
    case SSC_PLL_FREQ2:
        return "CA35SS_SSC_PLL_FREQ2";
    default:
        return "CA35SS_SSC_PLL_EN";
    }
}

static const char *ckc_dump_reg_name(enum ckc_sfr_block_id block_id, uint32_t offset)
{
    const struct ckc_dump_channel_regs *regs;
    uint32_t i;

    if (block_id == SSC__SFR) {
        return ckc_dump_ssc_reg_name(offset);
    }

    for (i = 0; i < sizeof(ckc_dump_channel_regs) / sizeof(ckc_dump_channel_regs[0]); i++) {
        regs = &ckc_dump_channel_regs[i];
        if (offset - regs->offset < 4U * CKC_NUM_CHANNELS) {
            return regs->names[(offset - regs->offset) / 4U];
        }
    }
    for (i = 0; i < ckc_num_rcc_reg_names; i++) {
        if (ckc_rcc_reg_names[i].offset == offset) {
            return ckc_rcc_reg_names[i].name;
        }
    }

    return "RCC";
}

static void ckc_dump_emit(struct ckc_dump_ctx *ctx, uint32_t offset, uint32_t value)
{
    const struct ckc_clock *clk = ckc_clock_get(ctx->node_id);
    enum ckc_sfr_block_id block_id = (enum ckc_sfr_block_id)clk->block_id;
    struct ckc_tool_reg_write *write;

    if (ctx->count < ctx->capacity) {
        write = &ctx->writes[ctx->count];
        write->node_id = ctx->node_id;
        write->block_id = block_id;
        write->phys_addr = (uint32_t)(ckc_mmio_get_phys(block_id, ctx->path) + offset);
        write->offset = (uint16_t)offset;
        write->value = value;
        write->clock_name = clk->name;
        write->reg_name = ckc_dump_reg_name(block_id, offset);
    }

    ctx->count++;
}

/* Current value without the bits of clear, and with those of set */
static void ckc_dump_emit_reg(struct ckc_dump_ctx *ctx, uint32_t offset, uint32_t clear,
                              uint32_t set)
{
    const struct ckc_clock *clk = ckc_clock_get(ctx->node_id);
    uint32_t val = ckc_dump_read((enum ckc_sfr_block_id)clk->block_id, offset);

    ckc_dump_emit(ctx, offset, (val & ~clear) | set);
}

/* The RTC source comes in a later write of its own. */
static void ckc_dump_emit_bdcr(struct ckc_dump_ctx *ctx, uint32_t clear, uint32_t set)
{
    ckc_dump_emit_reg(ctx, RCC_BDCR, clear | RCC_BDCR_LSERDY | RCC_BDCR_LSIRDY, set);
}

/* The HSI runs after a reset. */
static void ckc_dump_emit_osc(struct ckc_dump_ctx *ctx, enum ckc_node_id node_id)
{
    uint32_t rtc = RCC_BDCR_RTCSRC | RCC_BDCR_RTCCKEN;

    switch (node_id) {
    case CKC_HSE:
        ckc_dump_emit(ctx, RCC_OCENSETR, RCC_OCEN_HSEON);
        break;
    case CKC_MSI:
        if (ckc_dump_read(RCC__SFR, RCC_BDCR) & RCC_BDCR_MSIFREQSEL) {
            ckc_dump_emit_bdcr(ctx, rtc, 0);
        }
        ckc_dump_emit_reg(ctx, RCC_D3DCR, RCC_D3DCR_MSIRDY, RCC_D3DCR_MSION);
        break;
    case CKC_LSI:
        ckc_dump_emit_bdcr(ctx, rtc, RCC_BDCR_LSION);
        break;
    case CKC_LSE:
        ckc_dump_emit_bdcr(ctx, rtc, RCC_BDCR_LSEON);
        break;
    default:
        break;
    }
}

/* The PLL stays off while its registers change. */
static void ckc_dump_emit_fracpll(struct ckc_dump_ctx *ctx, const struct ckc_clock *clk)
{
    static const uint8_t regs[] = { RCC_PLLCFGR2, RCC_PLLCFGR3, RCC_PLLCFGR4,
                                    RCC_PLLCFGR5, RCC_PLLCFGR6, RCC_PLLCFGR7 };
    uint32_t cfgr1 = ckc_dump_read(RCC__SFR, clk->offset);
    uint32_t i;

    for (i = 0; i < sizeof(regs); i++) {
        ckc_dump_emit_reg(ctx, clk->offset + regs[i], 0, 0);
    }
    if (cfgr1 & RCC_PLLCFGR1_PLLEN) {
        ckc_dump_emit(ctx, clk->offset, RCC_PLLCFGR1_PLLEN | RCC_PLLCFGR1_SSMODRST);
        if (!(cfgr1 & RCC_PLLCFGR1_SSMODRST)) {
            ckc_dump_emit(ctx, clk->offset, RCC_PLLCFGR1_PLLEN);
        }
    }
}

static void ckc_dump_emit_cpupll(struct ckc_dump_ctx *ctx)
{
    bool enable = ckc_dump_read(SSC__SFR, SSC_PLL_EN) & SSC_PLL_EN_PLL_EN;

    ckc_dump_emit(ctx, SSC_PLL_EN, 0);
    ckc_dump_emit_reg(ctx, SSC_PLL_FREQ1, 0, 0);
    ckc_dump_emit_reg(ctx, SSC_PLL_FREQ2, 0, 0);
    if (enable) {
        ckc_dump_emit(ctx, SSC_PLL_EN, SSC_PLL_EN_PLL_EN);
        ckc_dump_emit(ctx, SSC_PLL_EN, SSC_PLL_EN_PLL_EN | SSC_PLL_EN_NRESET_SWPLL);
    }
}

/* The divider of LS_MCU comes before the clock that would make LS_MCU too fast without it. */
static void ckc_dump_emit_channel(struct ckc_dump_ctx *ctx, const struct ckc_clock *clk)
{
    if (ctx->node_id == CKC_ICN_HS_MCU) {
        ckc_dump_emit_reg(ctx, RCC_LSMCUDIVR, RCC_DIVR_RDY, 0);
    }
    ckc_dump_emit_reg(ctx, RCC_PREDIV_CFGR(clk->bit), 0, 0);
    ckc_dump_emit_reg(ctx, RCC_FINDIV_CFGR(clk->bit), 0, RCC_FINDIVCFGR_EN);
    ckc_dump_emit_reg(ctx, RCC_XBAR_CFGR(clk->bit), RCC_XBARCFGR_STS, RCC_XBARCFGR_EN);
}

static void ckc_dump_emit_div(struct ckc_dump_ctx *ctx, const struct ckc_clock *clk)
{
    switch (clk->sfr_type) {
    case CKC_DIV_LSMCU:
        break; /* with CKC_ICN_HS_MCU */
    case CKC_DIV_TIMG:
        ckc_dump_emit_reg(ctx, ctx->node_id == CKC_KER_TIMG1 ? RCC_APB1DIVR : RCC_APB2DIVR,
                          RCC_DIVR_RDY, 0);
        ckc_dump_emit_reg(ctx, clk->offset, RCC_DIVR_RDY, 0);
        break;
    case CKC_DIV_CPU1:
        ckc_dump_emit_reg(ctx, clk->offset, SSC_CHGCLKREQ_ACK | SSC_CHGCLKREQ_DIVSELACK,
                          SSC_CHGCLKREQ_REQ);
        break;
    default:
        ckc_dump_emit_reg(ctx, clk->offset, clk->sfr_type == CKC_DIV_APB ? RCC_DIVR_RDY : 0, 0);
        break;
    }
}

static void ckc_dump_emit_mux(struct ckc_dump_ctx *ctx, const struct ckc_clock *clk)
{
    if (clk->sfr_type == CKC_MUX_CPU1) {
        ckc_dump_emit_reg(ctx, clk->offset, SSC_CHGCLKREQ_ACK | SSC_CHGCLKREQ_DIVSELACK, 0);
    } else if (clk->sfr_type == CKC_MUX_MCO) {
        ckc_dump_emit_reg(ctx, clk->offset, 0, RCC_MCOCFGR_ON);
    } else if (clk->sfr_type == CKC_MUX_RTC) {
        ckc_dump_emit_bdcr(ctx, 0, RCC_BDCR_RTCCKEN);
    } else if (clk->offset == RCC_BDCR) {
        ckc_dump_emit_bdcr(ctx, 0, 0);
    } else {
        ckc_dump_emit_reg(ctx, clk->offset, clk->offset == RCC_D3DCR ? RCC_D3DCR_MSIRDY : 0, 0);
    }
}

static void ckc_dump_emit_clock(struct ckc_dump_ctx *ctx, enum ckc_node_id node_id)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);

    ctx->node_id = node_id;

    switch (clk->type) {
    case CKC_CLK_TYPE_LINK:
        break;
    case CKC_CLK_TYPE_PLL:
        if (clk->sfr_type == CKC_PLL_ID_CPUPLL) {
            ckc_dump_emit_cpupll(ctx);
        } else {
            ckc_dump_emit_fracpll(ctx, clk);
        }
        break;
    case CKC_CLK_TYPE_CHANNEL:
        ckc_dump_emit_channel(ctx, clk);
        break;
    case CKC_CLK_TYPE_DIV:
        ckc_dump_emit_div(ctx, clk);
        break;
    case CKC_CLK_TYPE_MUX:
        ckc_dump_emit_mux(ctx, clk);
        break;
    case CKC_CLK_TYPE_GATE:
        ckc_dump_emit_reg(ctx, clk->offset, 0, BIT(clk->bit));
        break;
    default:
        ckc_dump_emit_osc(ctx, node_id);
        break;
    }
}

/*
 * Writes for the chain of node_id, root first. Returns -ERANGE with *count set to the full
 * number of writes when capacity is too small.
 */
int ckc_target_dump_node_regs(enum ckc_node_id node_id, enum ckc_mmio_path path,
                              struct ckc_tool_reg_write *writes, uint32_t capacity, uint32_t *count)
{
    enum ckc_node_id chain[CKC_DUMP_CHAIN_MAX];
    struct ckc_dump_ctx ctx = {
        .writes = writes,
        .capacity = capacity,
        .path = path,
    };
    uint32_t depth;
    int ret;

    *count = 0;

    if ((uint32_t)path >= CKC_NUM_MMIO_PATH) {
        return -EINVAL;
    }

    ret = ckc_dump_collect_chain(node_id, chain, &depth);
    if (ret) {
        return ret;
    }

    while (depth > 0) {
        ckc_dump_emit_clock(&ctx, chain[--depth]);
    }

    *count = ctx.count;
    if (!ctx.count) {
        return -ENOENT;
    }

    return ctx.count > capacity ? -ERANGE : 0;
}

/* Text decoding */

/* Registers with the same fields, told by a part of their name */
struct ckc_dump_field {
    const char *reg;
    uint32_t mask;
    const char *label; /* in the order of the text; the first one of a register has no space */
};

static const struct ckc_dump_field ckc_dump_fields[] = {
    { "_XBAR", RCC_XBARCFGR_SEL, "sel=" },
    { "_XBAR", RCC_XBARCFGR_EN, " enable=" },
    { "_PREDIV", RCC_PREDIVCFGR_DIV, "prediv=" },
    { "_FINDIV", RCC_FINDIVCFGR_DIV, "findiv=" },
    { "_FINDIV", RCC_FINDIVCFGR_EN, " enable=" },
    { "CFGR1", RCC_PLLCFGR1_PLLEN, "enable=" },
    { "CFGR1", RCC_PLLCFGR1_SSMODRST, " ssmodrst=" },
    { "CFGR2", RCC_PLLCFGR2_FREFDIV, "frefdiv=" },
    { "CFGR2", RCC_PLLCFGR2_FBDIV, " fbdiv=" },
    { "CFGR3", RCC_PLLCFGR3_FRACIN, "fracin=" },
    { "CFGR3", RCC_PLLCFGR3_DOWNSPREAD, " downspread=" },
    { "CFGR3", RCC_PLLCFGR3_DACEN, " dacen=" },
    { "CFGR3", RCC_PLLCFGR3_SSCGDIS, " sscgdis=" },
    { "CFGR4", RCC_PLLCFGR4_DSMEN, "dsmen=" },
    { "CFGR4", RCC_PLLCFGR4_FOUTPOSTDIVEN, " out=" },
    { "CFGR4", RCC_PLLCFGR4_BYPASS, " bypass=" },
    { "CFGR5", RCC_PLLCFGR5_DIVVAL, "divval=" },
    { "CFGR5", RCC_PLLCFGR5_SPREAD, " spread=" },
    { "CFGR6", RCC_PLLCFGR6_POSTDIV1, "postdiv1=" },
    { "CFGR7", RCC_PLLCFGR7_POSTDIV2, "postdiv2=" },
    { "_OCENSETR", RCC_OCEN_HSION, "hsi=" },
    { "_OCENSETR", RCC_OCEN_HSEON, " hse=" },
    { "_D3DCR", RCC_D3DCR_MSION, "msi=" },
    { "_D3DCR", RCC_D3DCR_D3PERCKSEL, " d3percksel=" },
    { "_BDCR", RCC_BDCR_LSEON, "lse=" },
    { "_BDCR", RCC_BDCR_LSION, " lsi=" },
    { "_BDCR", RCC_BDCR_MSIFREQSEL, " msifreqsel=" },
    { "_BDCR", RCC_BDCR_RTCSRC, " rtcsrc=" },
    { "_BDCR", RCC_BDCR_RTCCKEN, " rtc_enable=" },
    { "_MCO", RCC_MCOCFGR_SEL, "sel=" },
    { "_MCO", RCC_MCOCFGR_ON, " enable=" },
    { "_RTCDIVR", RCC_RTCDIVR_RTCDIV, "div=" },
    { "_APB", RCC_APBDIVR_DIV, "div=" },
    { "_TIMG", RCC_TIMGPRER_PRE, "pre=" },
    { "_LSMCUDIVR", RCC_LSMCUDIVR_DIV, "div=" },
    { "_CHGCLKREQ", SSC_CHGCLKREQ_REQ, "req=" },
    { "_CHGCLKREQ", SSC_CHGCLKREQ_DIVSEL, " divsel=" },
    { "_PLL_FREQ1", SSC_PLL_FREQ1_FREFDIV, "frefdiv=" },
    { "_PLL_FREQ1", SSC_PLL_FREQ1_FBDIV, " fbdiv=" },
    { "_PLL_FREQ2", SSC_PLL_FREQ2_POSTDIV1, "postdiv1=" },
    { "_PLL_FREQ2", SSC_PLL_FREQ2_POSTDIV2, " postdiv2=" },
    { "_PLL_EN", SSC_PLL_EN_PLL_EN, "enable=" },
    { "_PLL_EN", SSC_PLL_EN_NRESET_SWPLL, " nreset_swpll=" },
};

/* Registers that are not in the list show the switch or the select of the clock they are for. */
int ckc_target_format_reg_detail(const struct ckc_tool_reg_write *write, char *buf,
                                 uint32_t buf_size)
{
    const char *name = ckc_dump_reg_name(write->block_id, write->offset);
    const struct ckc_clock *clk = ckc_clock_get(write->node_id);
    const struct ckc_dump_field *field;
    uint32_t pos = 0;
    uint32_t i;

    buf[0] = '\0';

    for (i = 0; i < sizeof(ckc_dump_fields) / sizeof(ckc_dump_fields[0]); i++) {
        field = &ckc_dump_fields[i];
        if (strstr(name, field->reg)) {
            pos = ckc_tool_append_dec(buf, buf_size, pos, field->label,
                                      (int64_t)ckc_field_get(field->mask, write->value), 0);
        }
    }
    if (!pos && clk && clk->type == CKC_CLK_TYPE_GATE) {
        pos = ckc_tool_append_dec(buf, buf_size, 0, "enable=", write->value >> clk->bit & 1, 0);
    }
    if (!pos && clk && clk->type == CKC_CLK_TYPE_MUX) {
        i = clk->sfr_type == CKC_MUX_1BIT ? 1 : 3;
        pos = ckc_tool_append_dec(buf, buf_size, 0, "sel=", write->value >> clk->bit & i, 0);
    }
    if (!pos) {
        pos = ckc_tool_append_str(buf, buf_size, 0, "value=0x");
        ckc_tool_append_hex(buf, buf_size, pos, write->value, 8);
    }

    return 0;
}
