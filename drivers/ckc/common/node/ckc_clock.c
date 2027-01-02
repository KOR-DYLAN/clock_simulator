// SPDX-License-Identifier: BSD-3-Clause
/* Clock tree lookup. */

#include "ckc_clock.h"
#include "ckc_core.h"
#include "ckc_mmio.h"

static uintptr_t ckc_clock_get_base(const struct ckc_clock *clk)
{
    return ckc_mmio_get_base((enum ckc_sfr_block_id)clk->block_id);
}

/* A build may leave out a register block: it has no address, and its nodes do not exist. */
const struct ckc_clock *ckc_clock_get(enum ckc_node_id node_id)
{
    const struct ckc_clock *clk = NULL;

    /* CKC_INVALID_NODE_ID is negative and turns into a large unsigned value */
    if ((uint32_t)node_id < (uint32_t)NUM_CKC_NODE) {
        clk = &ckc_clock_table[node_id];
        if (ckc_clock_get_base(clk) == 0U) {
            clk = NULL;
        }
    }

    return clk;
}

const struct ckc_clock *ckc_clock_get_typed(enum ckc_node_id node_id, enum ckc_clk_type type)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);

    return ((clk != NULL) && (ckc_clock_get_type(clk) == type)) ? clk : NULL;
}

/**
 * ckc_clock_get_parent() - Get the parent at a source select value
 * @clk: Clock node
 * @sel: Source select value; 0 for a node with a single parent
 *
 * Return: Parent node, or CKC_INVALID_NODE_ID when nothing is connected to the select value.
 */
enum ckc_node_id ckc_clock_get_parent(const struct ckc_clock *clk, uint32_t sel)
{
    enum ckc_node_id parent_id = CKC_INVALID_NODE_ID;

    if (sel < clk->num_parents) {
        parent_id = (clk->num_parents == 1U) ? clk->src.parent_id : clk->src.parents[sel];
    }

    return parent_id;
}

const struct ckc_clock *ckc_clock_get_source(const struct ckc_clock *clk, uint32_t sel)
{
    return ckc_clock_get(ckc_clock_get_parent(clk, sel));
}

/**
 * ckc_clock_find_parent() - Find the lowest source select value of a parent
 * @clk: Clock node
 * @parent_id: Parent to look for
 * @sel: Source select value
 *
 * Return: 0, or -ENODEV when the node cannot select the parent.
 */
int ckc_clock_find_parent(const struct ckc_clock *clk, enum ckc_node_id parent_id, uint32_t *sel)
{
    int ret = -ENODEV;
    uint32_t i;

    if (parent_id != CKC_INVALID_NODE_ID) {
        for (i = 0U; i < clk->num_parents; i++) {
            if (ckc_clock_get_parent(clk, i) == parent_id) {
                *sel = i;
                ret = 0;
                break;
            }
        }
    }

    return ret;
}

uintptr_t ckc_clock_get_addr(const struct ckc_clock *clk)
{
    return ckc_clock_get_base(clk) + clk->offset;
}

/* The lock is needed because a 64-bit value is not one access on every CPU. */
int64_t ckc_clock_get_external_rate(const struct ckc_clock *clk)
{
    int64_t rate;

    ckc_lock();
    rate = *clk->src.external_rate;
    ckc_unlock();

    return rate;
}

void ckc_clock_set_external_rate(const struct ckc_clock *clk, int64_t rate)
{
    ckc_lock();
    *clk->src.external_rate = rate;
    ckc_unlock();
}
