// SPDX-License-Identifier: BSD-3-Clause
/* Automatic gating of a clock, for a chip whose driver has none. */

#include "ckc.h"

int ckc_set_auto_gate(enum ckc_node_id node_id, bool enable)
{
    (void)node_id;
    (void)enable;

    return -EOPNOTSUPP;
}

int ckc_get_auto_gate(enum ckc_node_id node_id, bool *enable)
{
    (void)node_id;
    (void)enable;

    return -EOPNOTSUPP;
}
