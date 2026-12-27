// SPDX-License-Identifier: BSD-3-Clause
/* Reset control. */

#include "rst_mmio.h"
#include "rst_node_table.h"

/* Read attempts before the wait for a release gives up */
#define RST_RELEASE_POLL_MAX 1000000U

static const struct rst_lock_ops *rst_active_lock;

static const struct rst_node *rst_node_get(enum rst_node_id node_id)
{
    /* RST_INVALID_NODE_ID is negative and turns into a large unsigned value */
    return ((uint32_t)node_id < (uint32_t)NUM_RST_NODE) ? &rst_node_table[node_id] : NULL;
}

static uintptr_t rst_node_get_addr(const struct rst_node *node)
{
    return rst_mmio_get_base((enum rst_sfr_block_id)node->block_id) + node->offset;
}

static uint32_t rst_node_get_mask(const struct rst_node *node)
{
    return (uint32_t)1U << node->bit;
}

static int rst_wait_release(const struct rst_node *node)
{
    uint32_t mask = rst_node_get_mask(node);
    uint32_t released = node->active_high ? 0U : mask;
    int ret = -EBUSY;
    uint32_t i;

    for (i = 0U; i < RST_RELEASE_POLL_MAX; i++) {
        if ((rst_mmio_read32(rst_node_get_addr(node)) & mask) == released) {
            ret = 0;
            break;
        }
    }

    return ret;
}

/**
 * rst_set_lock_ops() - Register the lock around register changes
 * @ops: Lock functions, which must stay valid, or NULL for no lock
 *
 * Needed when several tasks, interrupts or cores call the driver. Do not change it while the driver
 * is in use.
 */
void rst_set_lock_ops(const struct rst_lock_ops *ops)
{
    rst_active_lock = ops;
}

static int rst_node_write(const struct rst_node *node, bool assert_reset)
{
    uintptr_t addr = rst_node_get_addr(node);
    uint32_t mask = rst_node_get_mask(node);
    bool wait = node->slow && !assert_reset;
    uint32_t reg;
    int ret;

    if (rst_active_lock != NULL) {
        rst_active_lock->lock();
    }

    reg = rst_mmio_read32(addr) & ~mask;
    if (assert_reset == node->active_high) {
        reg |= mask;
    }
    /* a slow release does not read back at once */
    ret = rst_mmio_write32(addr, reg, wait ? 0U : mask);

    if (rst_active_lock != NULL) {
        rst_active_lock->unlock();
    }

    return ((ret != 0) || !wait) ? ret : rst_wait_release(node);
}

/**
 * rst_set_state() - Assert or deassert a reset
 * @node_id: Reset node
 * @assert_reset: true to assert the reset
 *
 * Return: 0 or a negative error code.
 */
int rst_set_state(enum rst_node_id node_id, bool assert_reset)
{
    const struct rst_node *node = rst_node_get(node_id);

    return (node != NULL) ? rst_node_write(node, assert_reset) : -ENOENT;
}

/**
 * rst_get_state() - Tell whether a reset is asserted
 * @node_id: Reset node
 * @asserted: true while the reset is asserted
 *
 * Return: 0 or a negative error code.
 */
int rst_get_state(enum rst_node_id node_id, bool *asserted)
{
    const struct rst_node *node = rst_node_get(node_id);
    bool level;
    int ret = 0;

    if (asserted == NULL) {
        ret = -EINVAL;
    } else if (node == NULL) {
        ret = -ENOENT;
    } else {
        level = (rst_mmio_read32(rst_node_get_addr(node)) & rst_node_get_mask(node)) != 0U;
        *asserted = (level == node->active_high);
    }

    return ret;
}

#ifdef CONFIG_NODE_NAMES
/**
 * rst_get_name() - Get the name of a reset
 * @node_id: Reset node
 *
 * Return: Name, or NULL for an unknown node. Reserved bits have an empty name.
 */
const char *rst_get_name(enum rst_node_id node_id)
{
    const struct rst_node *node = rst_node_get(node_id);

    return (node != NULL) ? node->name : NULL;
}
#endif
