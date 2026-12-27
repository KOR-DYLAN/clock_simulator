// SPDX-License-Identifier: BSD-3-Clause
/* SAMA7G5 register dump: the writes of each clock in their order, and their text decoding. */

#include "ckc_bitfield.h"
#include "ckc_core.h"
#include "ckc_mmio.h"
#include "ckc_target_offset.h"
#include "ckc_target_pll_spec.h"
#include "ckc_tool_dump.h"

/* Power-on value of PMC_CPU_CKR: MAINCK, not divided */
#define CKC_DUMP_CPU_CKR_RESET 0x00000001U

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

const char *ckc_target_dump_reg_name(enum ckc_sfr_block_id block_id, uint32_t offset)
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

/* The choice of the oscillator comes in a write of its own, after the crystal runs. */
static void ckc_dump_emit_mor(struct ckc_dump_ctx *ctx, bool select)
{
    uint32_t val = ckc_dump_read(ctx, CKGR_MOR);

    val &= ~(CKGR_MOR_KEY | CKGR_MOR_ULP1 | CKGR_MOR_ULP2);
    val |= ckc_field_prep(CKGR_MOR_KEY, CKGR_MOR_KEY_PASSWD);
    if (!select) {
        val = (val & ~(CKGR_MOR_MOSCSEL | CKGR_MOR_CFDEN)) | CKGR_MOR_MOSCRCEN;
    }

    ckc_dump_emit(ctx, CKGR_MOR, val);
}

/*
 * The window registers reach the PLL with the write of UPDATE: first the ratio, then the switch,
 * and the modulation last.
 */
static void ckc_dump_emit_pll(struct ckc_dump_ctx *ctx, const struct ckc_clock *clk)
{
    uint32_t updt = (ckc_dump_read(ctx, PMC_PLL_UPDT) & PMC_PLL_UPDT_STUPTIM) | clk->bit;
    uintptr_t base = ckc_mmio_get_base(PMC__SFR);
    uint32_t ctrl0;
    uint32_t ctrl1;
    uint32_t ssr;

    ckc_lock();
    ckc_mmio_write32(base + PMC_PLL_UPDT, updt, 0);
    ctrl0 = ckc_dump_read(ctx, PMC_PLL_CTRL0);
    ctrl1 = ckc_dump_read(ctx, PMC_PLL_CTRL1);
    ssr = ckc_dump_read(ctx, PMC_PLL_SSR);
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
    uint32_t end = ckc_dump_read(ctx, PMC_CPU_CKR);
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
    ckc_dump_emit_reg(ctx, clk->offset, 0, 0);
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

void ckc_target_dump_emit_clock(struct ckc_dump_ctx *ctx, const struct ckc_clock *clk)
{
    switch (clk->type) {
    case CKC_CLK_TYPE_EXTERNAL:
        if (ctx->node_id == CKC_MAIN_XTAL) {
            ctx->block_id = PMC__SFR; /* the crystal is no node of a block, but its switch is */
            ckc_dump_emit_mor(ctx, false);
        }
        break;
    case CKC_CLK_TYPE_OSC_MUX:
        if (clk->block_id == SCKC__SFR) {
            ckc_dump_emit_reg(ctx, clk->offset, 0, 0);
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
        ckc_dump_emit_reg(ctx, clk->offset, 0, 0);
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

int ckc_target_format_reg_detail(const struct ckc_tool_reg_write *write, char *buf,
                                 uint32_t buf_size)
{
    const struct ckc_dump_field *field;
    uint32_t pos = 0;
    uint32_t i;

    if (write->block_id == SCKC__SFR) {
        if (write->offset == SCKC_CR) {
            ckc_dump_append_field(buf, buf_size, 0, "td_oscsel=", SCKC_CR_TD_OSCSEL,
                                  write->value);
        }
        return 0;
    }
    if (write->block_id != PMC__SFR) {
        return 0;
    }

    if (write->offset >= PMC_PCK(0) && write->offset <= PMC_PCK(7)) {
        pos = ckc_dump_append_field(buf, buf_size, 0, "css=", PMC_PCK_CSS, write->value);
        ckc_dump_append_field(buf, buf_size, pos, " pres=", PMC_PCK_PRES, write->value);
        return 0;
    }

    for (i = 0; i < sizeof(ckc_dump_fields) / sizeof(ckc_dump_fields[0]); i++) {
        field = &ckc_dump_fields[i];
        if (field->offset == write->offset) {
            pos = ckc_dump_append_field(buf, buf_size, pos, field->label, field->mask,
                                        write->value);
        }
    }
    if (!pos) {
        ckc_dump_append_value(buf, buf_size, 0, write->value);
    }

    return 0;
}
