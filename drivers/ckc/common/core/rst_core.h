/* SPDX-License-Identifier: BSD-3-Clause */
/* Reset of a module without the steps around it, for rst_state.c. */

#ifndef RST_CORE_H
#define RST_CORE_H

#include "rst.h"

/**
 * rst_node_set_reset() - Change the reset bit of a module, and nothing else
 * @node_id: Reset node
 * @assert_reset: true to assert the reset
 *
 * Return: 0 or a negative error code.
 */
int rst_node_set_reset(enum rst_node_id node_id, bool assert_reset);

#endif /* RST_CORE_H */
