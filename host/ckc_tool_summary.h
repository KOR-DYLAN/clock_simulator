/* SPDX-License-Identifier: BSD-3-Clause */
/* Clock tree listing: the part each chip adds to ckc_host_summary.c. */

#ifndef CKC_TOOL_SUMMARY_H
#define CKC_TOOL_SUMMARY_H

#include "ckc_clock.h"
#include "ckc_tool_internal.h"

struct ckc_summary_line {
    char text[320];
    uint32_t len;
};

/* Text that does not fit into the line is cut. */
void ckc_summary_add_str(struct ckc_summary_line *line, const char *str);
void ckc_summary_add_dec(struct ckc_summary_line *line, const char *label, int64_t value,
                         uint32_t width);
void ckc_summary_add_offset(struct ckc_summary_line *line, uint16_t offset);
void ckc_summary_add_status(struct ckc_summary_line *line, bool enable);

/* Fixed and external sources have no register, and so no block. */
bool ckc_summary_is_in_block(const struct ckc_clock *clk, enum ckc_sfr_block_id block_id);

/* May a tree of the block start at the node? */
bool ckc_target_summary_is_root(const struct ckc_clock *clk, enum ckc_sfr_block_id block_id);

/* Add the register fields of a node behind its rate. */
void ckc_target_summary_add_node(struct ckc_summary_line *line, enum ckc_node_id node_id,
                                 const struct ckc_clock *clk);

#endif /* CKC_TOOL_SUMMARY_H */
