// SPDX-License-Identifier: BSD-3-Clause
/* Resets and clock masks of the modules. */

#include "rst_core.h"
#include "rst_node_reg.h"
#include "ckc_access.h"
#include "ckc_core.h"
#include "ckc_mmio.h"
#include "ckc_trace.h"

uintptr_t rst_bit_get_addr(const struct rst_bit *bit)
{
    uintptr_t base = ckc_mmio_get_base((enum ckc_sfr_block_id)bit->block_id);

    return (base != 0U) ? (base + bit->offset) : 0U;
}

/* NULL for an unknown node */
static const struct rst_node *rst_node_get(enum rst_node_id node_id)
{
    /* RST_INVALID_NODE_ID is negative and turns into a large unsigned value */
    return ((uint32_t)node_id < (uint32_t)NUM_RST_NODE) ? &rst_node_table[node_id] : NULL;
}

/* A build may leave out a register block: it has no address, and its bits do not exist. */
static const struct rst_bit *rst_bit_check(const struct rst_bit *bit)
{
    return (rst_bit_get_addr(bit) != 0U) ? bit : NULL;
}

static const struct rst_bit *rst_node_get_reset(enum rst_node_id node_id)
{
    const struct rst_node *node = rst_node_get(node_id);

    return (node != NULL) ? rst_bit_check(&node->reset) : NULL;
}

static const struct rst_bit *rst_node_get_clock(enum rst_node_id node_id)
{
    const struct rst_node *node = rst_node_get(node_id);

    return (node != NULL) ? rst_bit_check(&node->clock) : NULL;
}

static uint32_t rst_bit_get_mask(const struct rst_bit *bit)
{
    return (uint32_t)1U << bit->bit;
}

/*
 * active: the module is in reset, or its clock stands. bit is NULL when the node does not have it.
 */
static int rst_bit_set(const struct rst_bit *bit, bool active)
{
    uint32_t mask;
    uint32_t reg;
    bool wait;
    int ret = (bit != NULL) ? ckc_access_open(bit->block_id) : -ENOENT;

    if (ret == 0) {
        mask = rst_bit_get_mask(bit);
        wait = bit->slow && !active;

        ckc_lock();
        reg = rst_bit_reg_read(bit) & ~mask;
        if (active == bit->active_high) {
            reg |= mask;
        }
        /* a slow release does not read back at once */
        ret = rst_bit_reg_write(bit, reg, wait ? 0U : mask);
        ckc_unlock();

        if ((ret == 0) && wait) {
            ret = ckc_mmio_poll32(rst_bit_get_addr(bit), mask, bit->active_high ? 0U : mask);
        }
    }

    return ret;
}

int rst_bit_get(const struct rst_bit *bit, bool *active)
{
    bool level;
    int ret = -ENOENT;

    if (bit != NULL) {
        level = (rst_bit_reg_read(bit) & rst_bit_get_mask(bit)) != 0U;
        *active = (level == bit->active_high);
        ret = 0;
    }

    return ret;
}

int rst_node_set_reset(enum rst_node_id node_id, bool assert_reset)
{
    return rst_bit_set(rst_node_get_reset(node_id), assert_reset);
}

/**
 * rst_get_state() - Tell whether the reset of a module is asserted
 * @node_id: Reset node
 * @asserted: true while the reset is asserted
 *
 * Return: 0 or a negative error code.
 */
int rst_get_state(enum rst_node_id node_id, bool *asserted)
{
    return (asserted != NULL) ? rst_bit_get(rst_node_get_reset(node_id), asserted) : -EINVAL;
}

/**
 * rst_set_clock() - Let the clock through to a module, or mask it
 * @node_id: Reset node
 * @enable: true to let the clock through
 *
 * Return: 0 or a negative error code.
 */
int rst_set_clock(enum rst_node_id node_id, bool enable)
{
    int ret;

    ckc_trace_module("rst_set_clock", node_id);
    ckc_trace_bool("enable", enable);
    ckc_trace_run();
    ret = rst_bit_set(rst_node_get_clock(node_id), !enable);
    ckc_trace_result("rst_set_clock", ret);

    return ret;
}

/**
 * rst_get_clock() - Tell whether the clock mask of a module is open
 * @node_id: Reset node
 * @enable: true while the clock goes through to the module
 *
 * It does not tell whether the source of the clock runs.
 *
 * Return: 0 or a negative error code.
 */
int rst_get_clock(enum rst_node_id node_id, bool *enable)
{
    bool masked = false;
    int ret = -EINVAL;

    if (enable != NULL) {
        ret = rst_bit_get(rst_node_get_clock(node_id), &masked);
        if (ret == 0) {
            *enable = !masked;
        }
    }

    return ret;
}

#ifdef CONFIG_NODE_NAMES
/**
 * rst_get_name() - Get the name of a module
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
