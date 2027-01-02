// SPDX-License-Identifier: BSD-3-Clause
/* Clock monitors, for a chip whose driver has none. */

#include "ckc.h"
#include "ckc_trace.h"

int ckc_monitor_start(enum ckc_monitor_id monitor_id, int64_t rate, uint32_t tolerance)
{
    ckc_trace_id("ckc_monitor_start", (int64_t)monitor_id);
    ckc_trace_dec("rate", rate);
    ckc_trace_dec("tolerance", (int64_t)tolerance);
    ckc_trace_run();
    ckc_trace_result("ckc_monitor_start", -EOPNOTSUPP);

    return -EOPNOTSUPP;
}

int ckc_monitor_stop(enum ckc_monitor_id monitor_id)
{
    ckc_trace_id("ckc_monitor_stop", (int64_t)monitor_id);
    ckc_trace_run();
    ckc_trace_result("ckc_monitor_stop", -EOPNOTSUPP);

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
