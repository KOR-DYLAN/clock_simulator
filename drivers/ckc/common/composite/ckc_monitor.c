// SPDX-License-Identifier: BSD-3-Clause
/* Clock monitors, for a chip whose driver has none. */

#include "ckc.h"

int ckc_monitor_start(enum ckc_monitor_id monitor_id, int64_t rate, uint32_t tolerance)
{
    (void)monitor_id;
    (void)rate;
    (void)tolerance;

    return -EOPNOTSUPP;
}

int ckc_monitor_stop(enum ckc_monitor_id monitor_id)
{
    (void)monitor_id;

    return -EOPNOTSUPP;
}

int ckc_monitor_get_status(enum ckc_monitor_id monitor_id, struct ckc_monitor_status *status)
{
    (void)monitor_id;
    (void)status;

    return -EOPNOTSUPP;
}

int ckc_monitor_get_rate(enum ckc_monitor_id monitor_id, int64_t *rate)
{
    (void)monitor_id;
    (void)rate;

    return -EOPNOTSUPP;
}
