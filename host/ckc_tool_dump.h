/* SPDX-License-Identifier: BSD-3-Clause */
/* Register dump: the part each chip adds to ckc_tool_dump.c. */

#ifndef CKC_TOOL_DUMP_H
#define CKC_TOOL_DUMP_H

#include "ckc_clock.h"
#include "ckc_tool_internal.h"

struct ckc_dump_ctx {
    struct ckc_tool_reg_write *writes;
    uint32_t capacity;
    uint32_t count;
    enum ckc_mmio_path path;
    enum ckc_node_id node_id; /* clock the writes belong to */
    enum ckc_sfr_block_id block_id;
};

/* Current value of a register in the block of the clock */
uint32_t ckc_dump_read(const struct ckc_dump_ctx *ctx, uint32_t offset);

/* Add a write to a register in the block of the clock. */
void ckc_dump_emit(struct ckc_dump_ctx *ctx, uint32_t offset, uint32_t value);

/* The same with the current value, without the bits of clear and with those of set */
void ckc_dump_emit_reg(struct ckc_dump_ctx *ctx, uint32_t offset, uint32_t clear, uint32_t set);

/* The text helpers write at buf[pos] and return the new position. */
uint32_t ckc_dump_append_field(char *buf, uint32_t buf_size, uint32_t pos, const char *label,
                               uint32_t mask, uint32_t value);
uint32_t ckc_dump_append_value(char *buf, uint32_t buf_size, uint32_t pos, uint32_t value);

/* Implemented by each target in host/<chipset>/, next to ckc_target_format_reg_detail() */

/*
 * Add the writes that bring the clock from its power-on state to its current setting and switch it
 * on. The sources of the clock are done.
 */
void ckc_target_dump_emit_clock(struct ckc_dump_ctx *ctx, const struct ckc_clock *clk);

const char *ckc_target_dump_reg_name(enum ckc_sfr_block_id block_id, uint32_t offset);

#endif /* CKC_TOOL_DUMP_H */
