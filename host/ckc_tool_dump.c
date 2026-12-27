// SPDX-License-Identifier: BSD-3-Clause
/*
 * Register dump of the tool API.
 *
 * Register writes that bring a clock chain from its power-on state to its current setting. Every
 * clock of the chain is switched on, except for a PLL that is off. Between two writes the hardware
 * has to report the clock as ready.
 */

#include "ckc_bitfield.h"
#include "ckc_host_mmio.h"
#include "ckc_mmio.h"
#include "ckc_target.h"
#include "ckc_tool_dump.h"

/* More levels than any clock tree has */
#define CKC_DUMP_CHAIN_MAX 10U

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

uint32_t ckc_dump_read(const struct ckc_dump_ctx *ctx, uint32_t offset)
{
    return ckc_mmio_read32(ckc_mmio_get_base(ctx->block_id) + offset);
}

void ckc_dump_emit(struct ckc_dump_ctx *ctx, uint32_t offset, uint32_t value)
{
    const struct ckc_clock *clk = ckc_clock_get(ctx->node_id);
    struct ckc_tool_reg_write *write;

    if (ctx->count < ctx->capacity) {
        write = &ctx->writes[ctx->count];
        write->node_id = ctx->node_id;
        write->block_id = ctx->block_id;
        write->phys_addr = (uint32_t)(ckc_mmio_get_phys(ctx->block_id, ctx->path) + offset);
        write->offset = (uint16_t)offset;
        write->value = value;
        write->clock_name = clk->name;
        write->reg_name = ckc_target_dump_reg_name(ctx->block_id, offset);
    }

    ctx->count++;
}

void ckc_dump_emit_reg(struct ckc_dump_ctx *ctx, uint32_t offset, uint32_t clear, uint32_t set)
{
    ckc_dump_emit(ctx, offset, (ckc_dump_read(ctx, offset) & ~clear) | set);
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
    const struct ckc_clock *clk;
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
        ctx.node_id = chain[--depth];
        clk = ckc_clock_get(ctx.node_id);
        ctx.block_id = (enum ckc_sfr_block_id)clk->block_id;
        ckc_target_dump_emit_clock(&ctx, clk);
    }

    *count = ctx.count;
    if (!ctx.count) {
        return -ENOENT;
    }

    return ctx.count > capacity ? -ERANGE : 0;
}

uint32_t ckc_dump_append_field(char *buf, uint32_t buf_size, uint32_t pos, const char *label,
                               uint32_t mask, uint32_t value)
{
    return ckc_tool_append_dec(buf, buf_size, pos, label, (int64_t)ckc_field_get(mask, value), 0);
}

uint32_t ckc_dump_append_value(char *buf, uint32_t buf_size, uint32_t pos, uint32_t value)
{
    pos = ckc_tool_append_str(buf, buf_size, pos, "value=0x");

    return ckc_tool_append_hex(buf, buf_size, pos, value, 8);
}
