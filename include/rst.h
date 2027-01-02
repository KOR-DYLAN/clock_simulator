/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Reset API of the driver.
 *
 * The clock functions are in ckc.h. Both share the registers and the lock of ckc_set_lock_ops().
 *
 * Functions returning int give 0 on success or one of these codes:
 *
 *   -EINVAL  bad argument, such as a NULL pointer
 *   -ENOENT  no such node
 *   -EBUSY   the block did not leave the reset in time
 *   -EIO     a register did not read back as written (CONFIG_MMIO_READBACK)
 */

#ifndef RST_H
#define RST_H

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "rst_node.h"

int rst_set_state(enum rst_node_id node_id, bool assert_reset);
int rst_get_state(enum rst_node_id node_id, bool *asserted);
#ifdef CONFIG_NODE_NAMES
const char *rst_get_name(enum rst_node_id node_id);
#endif

#endif /* RST_H */
