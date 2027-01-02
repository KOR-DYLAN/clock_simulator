// SPDX-License-Identifier: BSD-3-Clause
/* Q-channels, for a chip whose driver has none. */

#include "ckc.h"

int ckc_qch_set_mode(enum ckc_qch_id qch_id, enum ckc_qch_mode mode)
{
    (void)qch_id;
    (void)mode;

    return -EOPNOTSUPP;
}

int ckc_qch_get_mode(enum ckc_qch_id qch_id, enum ckc_qch_mode *mode)
{
    (void)qch_id;
    (void)mode;

    return -EOPNOTSUPP;
}

int ckc_qch_set_delay(enum ckc_qch_id qch_id, uint32_t cycles)
{
    (void)qch_id;
    (void)cycles;

    return -EOPNOTSUPP;
}

int ckc_qch_get_delay(enum ckc_qch_id qch_id, uint32_t *cycles)
{
    (void)qch_id;
    (void)cycles;

    return -EOPNOTSUPP;
}

int ckc_qch_get_status(enum ckc_qch_id qch_id, struct ckc_qch_status *status)
{
    (void)qch_id;
    (void)status;

    return -EOPNOTSUPP;
}
