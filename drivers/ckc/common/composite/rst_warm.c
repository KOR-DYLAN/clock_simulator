// SPDX-License-Identifier: BSD-3-Clause
/* Warm reset, for a chip whose driver has none. */

#include "rst.h"

int rst_run_warm_reset(enum rst_warm_reset_id warm_reset_id)
{
    (void)warm_reset_id;

    return -EOPNOTSUPP;
}
