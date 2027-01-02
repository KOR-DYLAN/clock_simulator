/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Reset API of the driver: the software resets and the clock masks of the modules.
 *
 * A node is a module. It has a reset, a clock mask or both, mostly as the same bit of two
 * registers. The clocks themselves are in ckc.h. Both share the lock of ckc_set_lock_ops().
 *
 * Each function switches one module, and nothing else. When the data sheet asks for an order of
 * several steps, the caller keeps it, or uses the functions of the chip that do so, if it has them.
 *
 * Functions returning int give 0 on success or one of these codes:
 *
 *   -EINVAL  bad argument, such as a NULL pointer
 *   -ENOENT  no such node, or the node does not have this control
 *   -EBUSY   the module did not leave the reset in time
 *   -EIO     a register did not read back as written (CONFIG_MMIO_READBACK)
 */

#ifndef RST_H
#define RST_H

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "rst_node.h"

/*
 * The two controls of a module are separate bits, and neither function changes the other one:
 *
 *   state  the software reset. true holds the module in reset: it stops and loses its settings, and
 *          has to be set up again after the release.
 *   clock  the mask between the clock and the module. false stops the clock at this module only: it
 *          stands still but keeps its settings, and goes on when the mask opens.
 *
 * Mind the opposite sense: true stops the module for the state, and lets it run for the clock.
 *
 * A module works when its reset is released, its mask is open and the clock itself runs. The mask
 * does not start, stop or change that clock: ckc_set_enable() and ckc_set_rate() of ckc.h do, for
 * all the modules behind it. Do not access the registers of a module that is in reset or masked.
 */

/* Software reset: true = in reset, false = released */
int rst_set_state(enum rst_node_id node_id, bool assert_reset);
int rst_get_state(enum rst_node_id node_id, bool *asserted);

/* Clock mask: true = the clock reaches the module, false = masked */
int rst_set_clock(enum rst_node_id node_id, bool enable);
int rst_get_clock(enum rst_node_id node_id, bool *enable);

#ifdef CONFIG_NODE_NAMES
const char *rst_get_name(enum rst_node_id node_id);
#endif

#endif /* RST_H */
