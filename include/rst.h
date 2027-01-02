/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Reset API of the driver: the software resets and the clock masks of the modules.
 *
 * A node is a module. It has a reset, a clock mask or both, mostly as the same bit of two
 * registers. The clocks themselves are in ckc.h. Both share the lock of ckc_set_lock_ops().
 *
 * On some chips a node can also be a whole sub-system, whose reset takes several steps in a fixed
 * order. rst_set_state() takes all of them. What the caller has to do before is in rst_node.h.
 *
 * To take a module into use, set its ports and the rates of its clocks while it is in reset, and
 * release it with rst_set_state(). That is all for a module whose clocks the driver knows. When the
 * data sheet asks for more steps, such as for a bus or a PHY, the caller takes them.
 *
 * Functions returning int give 0 on success or one of these codes, or one of ckc.h when a clock of
 * the module could not be switched:
 *
 *   -EINVAL      bad argument, such as a NULL pointer
 *   -ENOENT      no such node, or the node does not have this control
 *   -EBUSY       the hardware did not answer in time; rst_node.h tells how to go on
 *   -EPERM       another node has to change first, see rst_node.h, or a clock of the module has no
 *                rate yet
 *   -EACCES      the registers belong to another processor, or their write protection does not open
 *   -EIO         a register did not read back as written (CONFIG_MMIO_READBACK)
 *   -EOPNOTSUPP  not supported by this chip
 */

#ifndef RST_H
#define RST_H

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "rst_node.h"

/*
 * Stop a module and hold it in reset (true), or let it run (false).
 *
 * The function also switches what belongs to the module alone, in the order of the data sheet: its
 * clock mask, and the clocks and the further resets that the driver knows of it. A clock that it
 * shares stops with the last module in use. The clocks keep their source and rate. Any other clock
 * is left to the caller: see ckc_set_enable() of ckc.h.
 *
 * A module in reset loses its settings. false does not reset a module that runs already.
 *
 * Do not access the registers of a module that is in reset or whose clock is masked.
 */
int rst_set_state(enum rst_node_id node_id, bool assert_reset);
int rst_get_state(enum rst_node_id node_id, bool *asserted);

/*
 * Let the clock through to a module (true), or mask it (false), without a reset.
 *
 * Only needed to let a module stand for a while and keep its settings, or for a node that has a
 * mask but no reset. Mind the opposite sense: here true is the module that runs. The clock itself,
 * with all the other modules behind it, is not touched.
 */
int rst_set_clock(enum rst_node_id node_id, bool enable);
int rst_get_clock(enum rst_node_id node_id, bool *enable);

enum rst_warm_reset_id {
    RST_WARM_RESET_KEEP_SAFETY, /* blocks for functional safety keep running; see rst_node.h */
    RST_WARM_RESET_ALL,         /* those are reset too */

    NUM_RST_WARM_RESET
};

/*
 * Reset the application processor with its sub-systems, and wait until it has started again.
 *
 * Only for a chip with a further processor that keeps running, and only that one may call it. What
 * it has to do before is in rst_node.h. After an error, call the function again: it starts from the
 * beginning. Other chips give -EOPNOTSUPP.
 */
int rst_run_warm_reset(enum rst_warm_reset_id warm_reset_id);

#ifdef CONFIG_NODE_NAMES
const char *rst_get_name(enum rst_node_id node_id);
#endif

#endif /* RST_H */
