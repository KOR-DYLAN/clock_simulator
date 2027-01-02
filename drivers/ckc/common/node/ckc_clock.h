/* SPDX-License-Identifier: BSD-3-Clause */
/* Clock tree table and its lookup. */

#ifndef CKC_CLOCK_H
#define CKC_CLOCK_H

#include "ckc.h"
#include "ckc_sfr_block.h"
#include "ckc_target_types.h"

#define CKC_ARRAY_LEN(_array) (sizeof(_array) / sizeof((_array)[0]))

/* Entry of a source select table for a select value without a source */
#define CKC_NO_PARENT CKC_INVALID_NODE_ID

/**
 * struct ckc_clock - One node of the clock tree
 * @name: Node name
 * @src: Where the clock comes from
 * @src.parents: Node ids indexed by the source select, for more than one parent
 * @src.parent_id: The parent, for exactly one
 * @src.fixed_rate: Rate in Hz of a CKC_CLK_TYPE_FIXED node
 * @src.external_rate: Rate in Hz of a CKC_CLK_TYPE_EXTERNAL node, set at runtime
 * @offset: Control register in the block
 * @type: enum ckc_clk_type
 * @block_id: enum ckc_sfr_block_id
 * @num_parents: Number of source select values
 * @sfr_type: Register layout, or PLL model
 * @bit: Bit of a gate that shares its register
 *
 * The enumerations are stored in one byte to keep the table small.
 */
struct ckc_clock {
#ifdef CONFIG_NODE_NAMES
    const char *name;
#endif
    union {
        const enum ckc_node_id *parents;
        enum ckc_node_id parent_id;
        uint32_t fixed_rate;
        int64_t *external_rate;
    } src;
    uint16_t offset;
    uint8_t type;
    uint8_t block_id;
    uint8_t num_parents;
    uint8_t sfr_type;
    uint8_t bit;
};

#ifdef CONFIG_NODE_NAMES
#define CKC_NODE_NAME(_name) .name = (_name)
#else
#define CKC_NODE_NAME(_name)
#endif

/* Node with a control register and one hard-wired parent */
#define CKC_DECLARE_SINGLE(_id, _name, _type, _block_id, _parent, _offset, _sfr_type, _bit) \
    [_id] = { .src.parent_id = (_parent), \
              .offset = (_offset), \
              .type = (uint8_t)(_type), \
              .block_id = (uint8_t)(_block_id), \
              .num_parents = 1U, \
              .sfr_type = (_sfr_type), \
              .bit = (_bit), \
              CKC_NODE_NAME(_name) }

/* Node with a source select; _parents is a table indexed by the select value */
#define CKC_DECLARE_SELECT(_id, _name, _type, _block_id, _parents, _offset, _sfr_type) \
    [_id] = { .src.parents = (_parents), \
              .offset = (_offset), \
              .type = (uint8_t)(_type), \
              .block_id = (uint8_t)(_block_id), \
              .num_parents = (uint8_t)CKC_ARRAY_LEN(_parents), \
              .sfr_type = (_sfr_type), \
              CKC_NODE_NAME(_name) }

#define CKC_DECLARE_PLL(_id, _name, _block_id, _parent, _offset, _pll_id) \
    CKC_DECLARE_SINGLE(_id, _name, CKC_CLK_TYPE_PLL, _block_id, _parent, _offset, _pll_id, 0)

#define CKC_DECLARE_DIV(_id, _name, _block_id, _parent, _offset, _sfr_type) \
    CKC_DECLARE_SINGLE(_id, _name, CKC_CLK_TYPE_DIV, _block_id, _parent, _offset, _sfr_type, 0)

#define CKC_DECLARE_GATE_MASK(_id, _name, _block_id, _parent, _offset, _bit, _sfr_type) \
    CKC_DECLARE_SINGLE(_id, _name, CKC_CLK_TYPE_GATE, _block_id, _parent, _offset, _sfr_type, _bit)

#define CKC_DECLARE_FIXED(_id, _name, _rate) \
    [_id] = { .src.fixed_rate = (_rate), .type = (uint8_t)CKC_CLK_TYPE_FIXED, CKC_NODE_NAME(_name) }

#define CKC_DECLARE_EXTERNAL(_id, _name, _rate_ptr) \
    [_id] = { .src.external_rate = (_rate_ptr), \
              .type = (uint8_t)CKC_CLK_TYPE_EXTERNAL, \
              CKC_NODE_NAME(_name) }

/* Indexed by the node id; <chipset>/node/ckc_target_node.c */
extern const struct ckc_clock ckc_clock_table[NUM_CKC_NODE];

static inline enum ckc_clk_type ckc_clock_get_type(const struct ckc_clock *clk)
{
    return (enum ckc_clk_type)clk->type;
}

/* NULL for an unknown node */
const struct ckc_clock *ckc_clock_get(enum ckc_node_id node_id);

/* NULL for an unknown node or one of another type */
const struct ckc_clock *ckc_clock_get_typed(enum ckc_node_id node_id, enum ckc_clk_type type);

enum ckc_node_id ckc_clock_get_parent(const struct ckc_clock *clk, uint32_t sel);

/* The same as a clock; NULL when nothing is connected to the select value */
const struct ckc_clock *ckc_clock_get_source(const struct ckc_clock *clk, uint32_t sel);

int ckc_clock_find_parent(const struct ckc_clock *clk, enum ckc_node_id parent_id, uint32_t *sel);
uintptr_t ckc_clock_get_addr(const struct ckc_clock *clk);

int64_t ckc_clock_get_external_rate(const struct ckc_clock *clk);
void ckc_clock_set_external_rate(const struct ckc_clock *clk, int64_t rate);

#endif /* CKC_CLOCK_H */
