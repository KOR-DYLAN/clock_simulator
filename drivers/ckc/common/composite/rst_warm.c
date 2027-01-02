// SPDX-License-Identifier: BSD-3-Clause
/* Warm reset, for a chip whose driver has none. */

#include "rst.h"
#include "ckc_trace.h"

int rst_run_warm_reset(enum rst_warm_reset_id warm_reset_id)
{
    ckc_trace_id("rst_run_warm_reset", (int64_t)warm_reset_id);
    ckc_trace_run();
    ckc_trace_result("rst_run_warm_reset", -EOPNOTSUPP);

    return -EOPNOTSUPP;
}
