// SPDX-License-Identifier: BSD-3-Clause
/* Automatic gating of a clock, for a chip whose driver has none. */

#include "ckc.h"
#include "ckc_trace.h"

int ckc_set_auto_gate(enum ckc_node_id node_id, bool enable)
{
    ckc_trace_clock("ckc_set_auto_gate", node_id);
    ckc_trace_bool("enable", enable);
    ckc_trace_run();
    ckc_trace_result("ckc_set_auto_gate", -EOPNOTSUPP);

    return -EOPNOTSUPP;
}

int ckc_get_auto_gate(enum ckc_node_id node_id, bool *enable)
{
    (void)node_id;
    (void)enable;

    return -EOPNOTSUPP;
}
