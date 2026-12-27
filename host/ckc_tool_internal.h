/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Internals of the tool API.
 *
 * Text output and formatting helpers, and the target entry points behind ckc_tool.h.
 * Not part of the public API.
 */

#ifndef CKC_TOOL_INTERNAL_H
#define CKC_TOOL_INTERNAL_H

#include "ckc_tool.h"

/* Buffer size that holds any int64_t in decimal with digit grouping. */
#define CKC_TOOL_NUM_SIZE 32U

/* Text output and formatting, ckc_tool.c */

void ckc_log_puts(const char *str);

/*
 * The append helpers write at buf[pos], keep buf NUL-terminated within buf_size and return the new
 * position; text that does not fit is cut.
 */
uint32_t ckc_tool_append_str(char *buf, uint32_t buf_size, uint32_t pos, const char *str);

uint32_t ckc_tool_append_field(char *buf, uint32_t buf_size, uint32_t pos, const char *str,
                               uint32_t width);

uint32_t ckc_tool_append_dec(char *buf, uint32_t buf_size, uint32_t pos, const char *label,
                             int64_t value, uint32_t width);

uint32_t ckc_tool_append_hex(char *buf, uint32_t buf_size, uint32_t pos, uint32_t value,
                             uint32_t digits);

/* buf holds at least CKC_TOOL_NUM_SIZE characters. */
void ckc_tool_format_number(char *buf, int64_t value, bool commas);

/* Source the hardware currently feeds into a node, or CKC_INVALID_NODE_ID; ckc_host_info.c */
enum ckc_node_id ckc_host_get_parent(enum ckc_node_id node_id);

/* PLL settings of the chip, indexed by the PLL model (sfr_type); <chipset>/ckc_tool_pll.c */
extern const struct ckc_tool_pll_format ckc_host_pll_formats[];

/* Implemented by each target in host/<chipset>/ */

int ckc_target_get_num_nodes(uint32_t *num_nodes);

int ckc_target_get_node_info(enum ckc_node_id node_id, struct ckc_tool_node_info *info);

int ckc_target_get_sfr_block_info(enum ckc_sfr_block_id block_id,
                                  struct ckc_tool_sfr_block_info *info);

int ckc_target_get_mmio_path_info(enum ckc_mmio_path path, struct ckc_tool_mmio_path_info *info);

int ckc_target_get_sfr_size(enum ckc_sfr_block_id block_id, uint32_t *size);

int ckc_target_load_sfr_image(enum ckc_sfr_block_id block_id, const uint8_t *data, uint32_t size);

int ckc_target_write_sfr(enum ckc_sfr_block_id block_id, uint32_t offset, uint32_t value);

int ckc_target_setup_clock(enum ckc_node_id node_id, int64_t rate, enum ckc_node_id *pll_id);

int ckc_target_setup_pll_then_leaf(enum ckc_node_id pll_id, int64_t pll_rate,
                                   enum ckc_node_id leaf_id, int64_t leaf_rate);

int ckc_target_dump_node_regs(enum ckc_node_id node_id, enum ckc_mmio_path path,
                              struct ckc_tool_reg_write *writes, uint32_t capacity,
                              uint32_t *count);

int ckc_target_format_reg_detail(const struct ckc_tool_reg_write *write, char *buf,
                                 uint32_t buf_size);

int ckc_target_show_clock_summary(const char *name, enum ckc_sfr_block_id block_id);

#endif /* CKC_TOOL_INTERNAL_H */
