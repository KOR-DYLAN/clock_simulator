// SPDX-License-Identifier: BSD-3-Clause
/* Functions that not every chip has: what they give for a wrong id, or without the hardware. */

#include <stdbool.h>

#include "ckc.h"
#include "test.h"

static int num_locks;

static void count_lock(void)
{
    num_locks++;
}

static const struct ckc_lock_ops count_ops = {
    .lock = count_lock,
    .unlock = count_lock,
};

/* A chip has Q-channels whenever a clock of it can be gated automatically. */
static void test_auto_gate(void)
{
    bool enable = true;
    int id;

    for (id = 0; id < NUM_CKC_NODE && NUM_CKC_QCH == 0; id++) {
        CHECK_EQ(ckc_set_auto_gate((enum ckc_node_id)id, true), -EOPNOTSUPP);
        CHECK_EQ(ckc_get_auto_gate((enum ckc_node_id)id, &enable), -EOPNOTSUPP);
    }
    CHECK_EQ(enable, true);
}

static void test_qch(void)
{
    static const enum ckc_qch_id ids[] = { CKC_INVALID_QCH_ID, NUM_CKC_QCH };
    int expected = NUM_CKC_QCH == 0 ? -EOPNOTSUPP : -ENOENT;
    struct ckc_qch_status status = { .active = true };
    enum ckc_qch_mode mode = CKC_QCH_STOP;
    uint32_t cycles = 1;
    uint32_t i;

    for (i = 0; i < sizeof(ids) / sizeof(ids[0]); i++) {
        CHECK_EQ(ckc_qch_set_mode(ids[i], CKC_QCH_AUTO), expected);
        CHECK_EQ(ckc_qch_get_mode(ids[i], &mode), expected);
        CHECK_EQ(ckc_qch_set_delay(ids[i], 1), expected);
        CHECK_EQ(ckc_qch_get_delay(ids[i], &cycles), expected);
        CHECK_EQ(ckc_qch_get_status(ids[i], &status), expected);
    }

    /* the outputs stay as they are */
    CHECK_EQ(mode, CKC_QCH_STOP);
    CHECK_EQ(cycles, 1);
    CHECK_EQ(status.active, true);
}

static void test_monitor(void)
{
    static const enum ckc_monitor_id ids[] = { CKC_INVALID_MONITOR_ID, NUM_CKC_MONITOR };
    int expected = NUM_CKC_MONITOR == 0 ? -EOPNOTSUPP : -ENOENT;
    struct ckc_monitor_status status = { .running = true };
    int64_t rate = 1;
    uint32_t i;

    for (i = 0; i < sizeof(ids) / sizeof(ids[0]); i++) {
        CHECK_EQ(ckc_monitor_start(ids[i], CKC_MHZ(100), CKC_MONITOR_PERCENT(1)), expected);
        CHECK_EQ(ckc_monitor_stop(ids[i]), expected);
        CHECK_EQ(ckc_monitor_get_status(ids[i], &status), expected);
        CHECK_EQ(ckc_monitor_get_rate(ids[i], &rate), expected);
    }

    CHECK_EQ(status.running, true);
    CHECK_EQ(rate, 1);
}

int main(void)
{
    ckc_init();
    ckc_set_lock_ops(&count_ops);

    test_auto_gate();
    test_qch();
    test_monitor();

    /* nothing was written */
    CHECK_EQ(num_locks, 0);

    return test_result();
}
