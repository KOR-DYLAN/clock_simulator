/* SPDX-License-Identifier: BSD-3-Clause */
/* Status waits that time out, as with hardware that got stuck. */

#ifndef TIMEOUT_H
#define TIMEOUT_H

#include "ckc_sim.h"

/* A PLL lock is waited for to appear, a busy or request bit to clear. */
enum timeout_kind {
    TIMEOUT_NONE,
    TIMEOUT_LOCK,
    TIMEOUT_BUSY,
};

static enum timeout_kind timeout_kind;
static int timeout_skip;
static int num_timeouts;

static bool timeout_hook(uintptr_t addr, uint32_t mask, uint32_t expected)
{
    (void)addr;
    (void)mask;

    if (timeout_kind != (expected ? TIMEOUT_LOCK : TIMEOUT_BUSY)) {
        return false;
    }
    if (timeout_skip > 0) {
        timeout_skip--;
        return false;
    }
    num_timeouts++;

    return true;
}

/* Let every wait of a kind time out, after the first skip ones; TIMEOUT_NONE ends it. */
static void set_timeout(enum timeout_kind kind, int skip)
{
    timeout_kind = kind;
    timeout_skip = skip;
    num_timeouts = 0;
    ckc_sim_set_timeout_hook(timeout_hook);
}

#endif /* TIMEOUT_H */
