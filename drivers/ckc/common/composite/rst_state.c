// SPDX-License-Identifier: BSD-3-Clause
/*
 * Reset of a module that needs no other step. A chip whose modules do need some has its own source
 * file.
 */

#include "rst.h"
#include "rst_core.h"

/**
 * rst_set_state() - Stop a module and hold it in reset, or let it run
 * @node_id: Reset node
 * @assert_reset: true to stop the module
 *
 * Return: 0 or a negative error code.
 */
int rst_set_state(enum rst_node_id node_id, bool assert_reset)
{
    return rst_node_set_reset(node_id, assert_reset);
}
