// SPDX-License-Identifier: BSD-3-Clause
/*
 * SAMA7G5 register dump of the tool API.
 *
 * Register writes that bring a clock chain from its power-on state to its current setting, and
 * their text decoding. Every clock of the chain is switched on, except for a PLL that is off.
 * Between two writes the hardware has to report the clock as ready.
 */

#include "ckc_bitfield.h"
#include "ckc_clock.h"
#include "ckc_core.h"
#include "ckc_host_mmio.h"
#include "ckc_mmio.h"
#include "ckc_target.h"
#include "ckc_target_offset.h"
#include "ckc_target_pll_spec.h"
#include "ckc_tool_internal.h"

/* gate, MCK1, MCK0, FCLK, PLL, MAINCK, crystal; with headroom */
#define CKC_DUMP_CHAIN_MAX 10U

/* Power-on value of PMC_CPU_CKR: MAINCK, not divided */
#define CKC_DUMP_CPU_CKR_RESET 0x00000001U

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

static uint32_t ckc_dump_read(uint32_t offset)
{
    return ckc_mmio_read32(ckc_mmio_get_base(PMC__SFR) + offset);
}

/* PMC_MCR and PMC_PCR show the clock whose number was written last. */
static uint32_t ckc_dump_read_indexed(const struct ckc_clock *clk)
{
    uintptr_t addr = ckc_clock_get_addr(clk);
    uint32_t val;

    ckc_lock();
    ckc_mmio_write32(addr, clk->bit, 0);
    val = ckc_mmio_read32(addr);
    ckc_unlock();

    return val;
}

static const char *ckc_dump_reg_name(enum ckc_sfr_block_id block_id, uint32_t offset)
{
    static const char *const pck_names[] = {
        "PMC_PCK0", "PMC_PCK1", "PMC_PCK2", "PMC_PCK3",
        "PMC_PCK4", "PMC_PCK5", "PMC_PCK6", "PMC_PCK7",
    };

    if (block_id == SCKC__SFR) {
        return "SCKC_CR";
    }
    if (offset >= PMC_PCK(0) && offset <= PMC_PCK(7)) {
        return pck_names[(offset - PMC_PCK(0)) / 4];
    }

    switch (offset) {
    case PMC_SCER:
        return "PMC_SCER";
    case PMC_SCDR:
        return "PMC_SCDR";
    case PMC_PLL_CTRL0:
        return "PMC_PLL_CTRL0";
    case PMC_PLL_CTRL1:
        return "PMC_PLL_CTRL1";
    case PMC_PLL_SSR:
        return "PMC_PLL_SSR";
    case PMC_PLL_ACR:
        return "PMC_PLL_ACR";
    case PMC_PLL_UPDT:
        return "PMC_PLL_UPDT";
    case CKGR_MOR:
        return "CKGR_MOR";
    case PMC_CPU_CKR:
        return "PMC_CPU_CKR";
    case PMC_CPU_RATIO:
        return "PMC_CPU_RATIO";
    case PMC_MCR:
        return "PMC_MCR";
    default:
        return "PMC_PCR";
    }
}

static void ckc_dump_emit(struct ckc_dump_ctx *ctx, uint32_t offset, uint32_t value)
{
    const struct ckc_clock *clk = ckc_clock_get(ctx->node_id);
    enum ckc_sfr_block_id block_id = (enum ckc_sfr_block_id)clk->block_id;
    struct ckc_tool_reg_write *write;

    if (clk->type == CKC_CLK_TYPE_EXTERNAL) {
        block_id = PMC__SFR; /* the crystal is no node of a block, but its switch is */
    }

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

/* The choice of the oscillator comes in a write of its own, after the crystal runs. */
static void ckc_dump_emit_mor(struct ckc_dump_ctx *ctx, bool select)
{
    uint32_t val = ckc_dump_read(CKGR_MOR);

    val &= ~(CKGR_MOR_KEY | CKGR_MOR_ULP1 | CKGR_MOR_ULP2);
    val |= ckc_field_prep(CKGR_MOR_KEY, CKGR_MOR_KEY_PASSWD);
    if (!select) {
        val = (val & ~(CKGR_MOR_MOSCSEL | CKGR_MOR_CFDEN)) | CKGR_MOR_MOSCRCEN;
    }

    ckc_dump_emit(ctx, CKGR_MOR, val);
}

/*
 * The window registers reach the PLL with the write of UPDATE: first the ratio, then the switch, and
 * the modulation last.
 */
static void ckc_dump_emit_pll(struct ckc_dump_ctx *ctx, const struct ckc_clock *clk)
{
    uint32_t updt = (ckc_dump_read(PMC_PLL_UPDT) & PMC_PLL_UPDT_STUPTIM) | clk->bit;
    uintptr_t base = ckc_mmio_get_base(PMC__SFR);
    uint32_t ctrl0;
    uint32_t ctrl1;
    uint32_t ssr;

    ckc_lock();
    ckc_mmio_write32(base + PMC_PLL_UPDT, updt, 0);
    ctrl0 = ckc_dump_read(PMC_PLL_CTRL0);
    ctrl1 = ckc_dump_read(PMC_PLL_CTRL1);
    ssr = ckc_dump_read(PMC_PLL_SSR);
    ckc_unlock();

    ckc_dump_emit(ctx, PMC_PLL_UPDT, updt);
    ckc_dump_emit(ctx, PMC_PLL_ACR, CKC_PLL_ACR_VAL);
    ckc_dump_emit(ctx, PMC_PLL_CTRL1, ctrl1);
    ckc_dump_emit(ctx, PMC_PLL_UPDT, updt | PMC_PLL_UPDT_UPDATE);
    ckc_dump_emit(ctx, PMC_PLL_CTRL0, ctrl0);
    ckc_dump_emit(ctx, PMC_PLL_UPDT, updt | PMC_PLL_UPDT_UPDATE);
    if (ssr & PMC_PLL_SSR_ENSPREAD) {
        ckc_dump_emit(ctx, PMC_PLL_SSR, ssr);
        ckc_dump_emit(ctx, PMC_PLL_UPDT, updt | PMC_PLL_UPDT_UPDATE);
    }
}

/*
 * One field per write. The divider of MCK0 is written with the CPU clock and before it, because
 * MCK0 would be too fast without it.
 */
static void ckc_dump_emit_cpu(struct ckc_dump_ctx *ctx)
{
    static const uint32_t fields[] = { PMC_CPU_CKR_MDIV, PMC_CPU_CKR_PRES, PMC_CPU_CKR_CSS };
    uint32_t end = ckc_dump_read(PMC_CPU_CKR);
    uint32_t val = CKC_DUMP_CPU_CKR_RESET;
    uint32_t i;

    for (i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
        if ((val ^ end) & fields[i]) {
            val = (val & ~fields[i]) | (end & fields[i]);
            ckc_dump_emit(ctx, PMC_CPU_CKR, val);
        }
    }
    if (val == CKC_DUMP_CPU_CKR_RESET) {
        ckc_dump_emit(ctx, PMC_CPU_CKR, val);
    }
}

static void ckc_dump_emit_pck(struct ckc_dump_ctx *ctx, const struct ckc_clock *clk)
{
    ckc_dump_emit(ctx, PMC_SCDR, PMC_SCSR_PCK(clk->bit));
    ckc_dump_emit(ctx, clk->offset, ckc_dump_read(clk->offset));
    ckc_dump_emit(ctx, PMC_SCER, PMC_SCSR_PCK(clk->bit));
}

/* MCKx and generic clocks: the setting first, then the switch */
static void ckc_dump_emit_indexed(struct ckc_dump_ctx *ctx, const struct ckc_clock *clk,
                                  uint32_t cmd, uint32_t enable)
{
    uint32_t val = ckc_dump_read_indexed(clk) | cmd;

    ckc_dump_emit(ctx, clk->offset, val & ~enable);
    ckc_dump_emit(ctx, clk->offset, val | enable);
}

static void ckc_dump_emit_clock(struct ckc_dump_ctx *ctx, enum ckc_node_id node_id)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);

    ctx->node_id = node_id;

    switch (clk->type) {
    case CKC_CLK_TYPE_EXTERNAL:
        if (node_id == CKC_MAIN_XTAL) {
            ckc_dump_emit_mor(ctx, false);
        }
        break;
    case CKC_CLK_TYPE_OSC_MUX:
        if (clk->block_id == SCKC__SFR) {
            ckc_dump_emit(ctx, clk->offset, ckc_mmio_read32(ckc_clock_get_addr(clk)));
        } else {
            ckc_dump_emit_mor(ctx, true);
        }
        break;
    case CKC_CLK_TYPE_PLL:
        ckc_dump_emit_pll(ctx, clk);
        break;
    case CKC_CLK_TYPE_FCLK:
        ckc_dump_emit_cpu(ctx);
        break;
    case CKC_CLK_TYPE_RATIO:
        ckc_dump_emit(ctx, clk->offset, ckc_dump_read(clk->offset));
        break;
    case CKC_CLK_TYPE_MCK:
        ckc_dump_emit_indexed(ctx, clk, PMC_MCR_CMD, PMC_MCR_EN);
        break;
    case CKC_CLK_TYPE_PCK:
        ckc_dump_emit_pck(ctx, clk);
        break;
    case CKC_CLK_TYPE_GCLK:
        ckc_dump_emit_indexed(ctx, clk, PMC_PCR_CMD, PMC_PCR_GCLKEN);
        break;
    case CKC_CLK_TYPE_GATE:
        ckc_dump_emit(ctx, clk->offset, ckc_dump_read_indexed(clk) | PMC_PCR_CMD | PMC_PCR_EN);
        break;
    default:
        /* no register, or one that was written with the parent */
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

struct ckc_dump_field {
    uint32_t offset;
    uint32_t mask;
    const char *label; /* in the order of the text; the first one of a register has no space */
};

static const struct ckc_dump_field ckc_dump_fields[] = {
    { PMC_PLL_UPDT, PMC_PLL_UPDT_ID, "pll=" },
    { PMC_PLL_UPDT, PMC_PLL_UPDT_UPDATE, " update=" },
    { PMC_PLL_CTRL0, PMC_PLL_CTRL0_DIVPMC, "divpmc=" },
    { PMC_PLL_CTRL0, PMC_PLL_CTRL0_DIVIO, " divio=" },
    { PMC_PLL_CTRL0, PMC_PLL_CTRL0_ENPLL, " enable=" },
    { PMC_PLL_CTRL0, PMC_PLL_CTRL0_ENPLLCK, " out=" },
    { PMC_PLL_CTRL0, PMC_PLL_CTRL0_ENIOPLLCK, " io_out=" },
    { PMC_PLL_CTRL1, PMC_PLL_CTRL1_MUL, "mul=" },
    { PMC_PLL_CTRL1, PMC_PLL_CTRL1_FRACR, " fracr=" },
    { PMC_PLL_SSR, PMC_PLL_SSR_STEP, "step=" },
    { PMC_PLL_SSR, PMC_PLL_SSR_NSTEP, " nstep=" },
    { PMC_PLL_SSR, PMC_PLL_SSR_ENSPREAD, " enable=" },
    { CKGR_MOR, CKGR_MOR_MOSCXTEN, "xtal=" },
    { CKGR_MOR, CKGR_MOR_MOSCRCEN, " rc=" },
    { CKGR_MOR, CKGR_MOR_MOSCSEL, " moscsel=" },
    { PMC_CPU_CKR, PMC_CPU_CKR_CSS, "css=" },
    { PMC_CPU_CKR, PMC_CPU_CKR_PRES, " pres=" },
    { PMC_CPU_CKR, PMC_CPU_CKR_MDIV, " mdiv=" },
    { PMC_CPU_RATIO, PMC_CPU_RATIO_RATIO, "ratio=" },
    { PMC_MCR, PMC_MCR_ID, "mck=" },
    { PMC_MCR, PMC_MCR_CSS, " css=" },
    { PMC_MCR, PMC_MCR_DIV, " div=" },
    { PMC_MCR, PMC_MCR_EN, " enable=" },
    { PMC_PCR, PMC_PCR_PID, "pid=" },
    { PMC_PCR, PMC_PCR_GCLKCSS, " gclkcss=" },
    { PMC_PCR, PMC_PCR_GCLKDIV, " gclkdiv=" },
    { PMC_PCR, PMC_PCR_EN, " enable=" },
    { PMC_PCR, PMC_PCR_GCLKEN, " gclk_enable=" },
};

static uint32_t ckc_dump_append(char *buf, uint32_t buf_size, uint32_t pos, const char *label,
                                uint32_t mask, uint32_t value)
{
    return ckc_tool_append_dec(buf, buf_size, pos, label, (int64_t)ckc_field_get(mask, value), 0);
}

int ckc_target_format_reg_detail(const struct ckc_tool_reg_write *write, char *buf,
                                 uint32_t buf_size)
{
    const struct ckc_dump_field *field;
    uint32_t pos = 0;
    uint32_t i;

    buf[0] = '\0';

    if (write->block_id == SCKC__SFR) {
        if (write->offset == SCKC_CR) {
            ckc_dump_append(buf, buf_size, 0, "td_oscsel=", SCKC_CR_TD_OSCSEL, write->value);
        }
        return 0;
    }
    if (write->block_id != PMC__SFR) {
        return 0;
    }

    if (write->offset >= PMC_PCK(0) && write->offset <= PMC_PCK(7)) {
        pos = ckc_dump_append(buf, buf_size, 0, "css=", PMC_PCK_CSS, write->value);
        ckc_dump_append(buf, buf_size, pos, " pres=", PMC_PCK_PRES, write->value);
        return 0;
    }

    for (i = 0; i < sizeof(ckc_dump_fields) / sizeof(ckc_dump_fields[0]); i++) {
        field = &ckc_dump_fields[i];
        if (field->offset == write->offset) {
            pos = ckc_dump_append(buf, buf_size, pos, field->label, field->mask, write->value);
        }
    }
    if (!pos) {
        pos = ckc_tool_append_str(buf, buf_size, 0, "value=0x");
        ckc_tool_append_hex(buf, buf_size, pos, write->value, 8);
    }

    return 0;
}
