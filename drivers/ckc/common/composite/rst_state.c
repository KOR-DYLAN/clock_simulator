// SPDX-License-Identifier: BSD-3-Clause
/*
 * Reset of a module that needs no other step. A chip whose modules do need some has its own source
 * file.
 */

#include "rst.h"
#include "rst_core.h"
#include "ckc_trace.h"

/**
 * rst_set_state() - Stop a module and hold it in reset, or let it run
 * @node_id: Reset node
 * @assert_reset: true to stop the module
 *
 * Return: 0 or a negative error code.
 */
int rst_set_state(enum rst_node_id node_id, bool assert_reset)
{
    int ret;

    ckc_trace_module("rst_set_state", node_id);
    ckc_trace_bool("assert_reset", assert_reset);
    ckc_trace_run();
    ret = rst_node_set_reset(node_id, assert_reset);
    ckc_trace_result("rst_set_state", ret);

    return ret;
}
