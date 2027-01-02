/* SPDX-License-Identifier: BSD-3-Clause */
/* Reset node table. */

#ifndef RST_NODE_TABLE_H
#define RST_NODE_TABLE_H

#include "rst.h"
#include "ckc_sfr_block.h"

/* Level that asserts a reset */
#define RST_SFR_RESET_TYPE0 0U /* 0: assert, 1: deassert */
#define RST_SFR_RESET_TYPE1 1U /* 1: assert, 0: deassert */

/* Level that stops the clock */
#define RST_SFR_CLOCK_TYPE0 0U /* 0: stop, 1: run */
#define RST_SFR_CLOCK_TYPE1 1U /* 1: stop, 0: run */

/**
 * struct rst_bit - Register bit that holds a module in reset, or stops its clock
 * @offset: Register in the block
 * @block_id: enum ckc_sfr_block_id, or CKC_INVALID_SFR_BLOCK_ID when the module has no such bit
 * @bit: Bit position in the register
 * @active_high: The module is in reset, or has no clock, while the bit is 1
 * @slow: The bit shows the reset until the module has left it
 */
struct rst_bit {
    uint16_t offset;
    uint8_t block_id;
    uint8_t bit : 5;
    bool active_high : 1;
    bool slow : 1;
};

/**
 * struct rst_node - One module
 * @name: Node name
 * @reset: Software reset
 * @clock: Clock mask
 */
struct rst_node {
#ifdef CONFIG_NODE_NAMES
    const char *name;
#endif
    struct rst_bit reset;
    struct rst_bit clock;
};

#ifdef CONFIG_NODE_NAMES
#define RST_NODE_NAME(_name) .name = (_name)
#else
#define RST_NODE_NAME(_name)
#endif

#define RST_BIT_FLAGS(_block_id, _offset, _bit, _sfr_type, _slow) \
    { .offset = (_offset), \
      .block_id = (uint8_t)(_block_id), \
      .bit = (_bit), \
      .active_high = ((_sfr_type) == 1U), \
      .slow = (_slow) }

#define RST_NO_BIT RST_BIT_FLAGS(CKC_INVALID_SFR_BLOCK_ID, 0U, 0U, 0U, false)

/* Module with a reset alone */
#define RST_DECLARE_NODE(_id, _name, _block_id, _offset, _bit, _sfr_type) \
    [_id] = { .reset = RST_BIT_FLAGS(_block_id, _offset, _bit, _sfr_type, false), \
              .clock = RST_NO_BIT, \
              RST_NODE_NAME(_name) }

/* The same, but a release waits until the bit reads back as released. */
#define RST_DECLARE_SLOW_NODE(_id, _name, _block_id, _offset, _bit, _sfr_type) \
    [_id] = { .reset = RST_BIT_FLAGS(_block_id, _offset, _bit, _sfr_type, true), \
              .clock = RST_NO_BIT, \
              RST_NODE_NAME(_name) }

/* Module with a clock mask alone */
#define RST_DECLARE_CLOCK_NODE(_id, _name, _block_id, _offset, _bit, _sfr_type) \
    [_id] = { .reset = RST_NO_BIT, \
              .clock = RST_BIT_FLAGS(_block_id, _offset, _bit, _sfr_type, false), \
              RST_NODE_NAME(_name) }

/* Module with both */
#define RST_DECLARE_MODULE(_id, _name, _rst_block, _rst_offset, _rst_bit, _rst_type, \
                           _clk_block, _clk_offset, _clk_bit, _clk_type) \
    [_id] = { .reset = RST_BIT_FLAGS(_rst_block, _rst_offset, _rst_bit, _rst_type, false), \
              .clock = RST_BIT_FLAGS(_clk_block, _clk_offset, _clk_bit, _clk_type, false), \
              RST_NODE_NAME(_name) }

/* Indexed by the node id; <chipset>/node/rst_target_node.c */
extern const struct rst_node rst_node_table[NUM_RST_NODE];

#endif /* RST_NODE_TABLE_H */
