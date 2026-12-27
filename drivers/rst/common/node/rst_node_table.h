/* SPDX-License-Identifier: BSD-3-Clause */
/* Reset node table. */

#ifndef RST_NODE_TABLE_H
#define RST_NODE_TABLE_H

#include "rst.h"
#include "rst_sfr_block.h"

/* Level that asserts a reset */
enum rst_sfr_reset_type {
    RST_SFR_RESET_TYPE0 = 0, /* 0: assert, 1: deassert */
    RST_SFR_RESET_TYPE1      /* 1: assert, 0: deassert */
};

/**
 * struct rst_node - One reset
 * @name: Node name
 * @offset: Reset register in the block
 * @block_id: enum rst_sfr_block_id
 * @bit: Bit position in the register
 * @active_high: The reset is asserted while the bit is 1
 * @slow: The bit shows the reset until the block has left it
 */
struct rst_node {
#ifdef CONFIG_NODE_NAMES
    const char *name;
#endif
    uint16_t offset;
    uint8_t block_id;
    uint8_t bit : 5;
    uint8_t active_high : 1;
    uint8_t slow : 1;
};

#ifdef CONFIG_NODE_NAMES
#define RST_NODE_NAME(_name) .name = (_name)
#else
#define RST_NODE_NAME(_name)
#endif

#define RST_DECLARE_NODE(_id, _name, _block_id, _offset, _bit, _sfr_type) \
    RST_DECLARE_NODE_FLAGS(_id, _name, _block_id, _offset, _bit, _sfr_type, 0)

/* A release waits until the bit reads back as released. */
#define RST_DECLARE_SLOW_NODE(_id, _name, _block_id, _offset, _bit, _sfr_type) \
    RST_DECLARE_NODE_FLAGS(_id, _name, _block_id, _offset, _bit, _sfr_type, 1)

#define RST_DECLARE_NODE_FLAGS(_id, _name, _block_id, _offset, _bit, _sfr_type, _slow) \
    [_id] = { .offset = (_offset), \
              .block_id = (_block_id), \
              .bit = (_bit), \
              .active_high = (_sfr_type) == RST_SFR_RESET_TYPE1, \
              .slow = (_slow), \
              RST_NODE_NAME(_name) }

/* Indexed by the node id; <chipset>/node/rst_target_node.c */
extern const struct rst_node rst_node_table[NUM_RST_NODE];

#endif /* RST_NODE_TABLE_H */
