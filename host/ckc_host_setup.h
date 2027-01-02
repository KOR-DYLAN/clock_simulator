/* SPDX-License-Identifier: BSD-3-Clause */
/* Clock setup: what the chips share. */

#ifndef CKC_HOST_SETUP_H
#define CKC_HOST_SETUP_H

#include "ckc_clock.h"

/* PLL and its rate for a clock */
struct ckc_setup_choice {
    enum ckc_node_id pll_id;
    uint32_t sel;
    int64_t pll_rate;
    int64_t error; /* of the clock, in Hz */
    bool exact;
};

/* How a chip chooses a PLL */
struct ckc_setup_ops {
    bool fastest;     /* take the fastest PLL rate that a divisor brings to the wanted one */
    bool closest;     /* compare the PLLs by their error, and not only for an exact rate */
    int64_t max_rate; /* highest PLL rate the clock can take; 0 for no limit */

    /* A clock that is on, but feeds nothing: its PLL is free. NULL when every clock counts. */
    bool (*is_idle)(enum ckc_node_id node_id);

    /* Get a PLL ready for the clock; an error when the clock cannot take it. */
    int (*prepare)(enum ckc_node_id pll_id, enum ckc_node_id node_id);
};

bool ckc_setup_is_pll(enum ckc_node_id node_id);
bool ckc_setup_is_on(enum ckc_node_id node_id);

/* Does the clock take parent_id now? */
bool ckc_setup_uses(enum ckc_node_id node_id, enum ckc_node_id parent_id);

/* PLL that feeds the clock now, or CKC_INVALID_NODE_ID */
enum ckc_node_id ckc_setup_find_pll(enum ckc_node_id node_id);

/* Does a running clock other than these two take the PLL? CKC_INVALID_NODE_ID is no clock. */
bool ckc_setup_pll_is_shared(enum ckc_node_id pll_id, enum ckc_node_id node_id,
                             enum ckc_node_id other_id);

/* The same without the clocks that is_idle names; NULL for none */
bool ckc_setup_pll_has_users(enum ckc_node_id pll_id, enum ckc_node_id node_id,
                             enum ckc_node_id other_id, bool (*is_idle)(enum ckc_node_id node_id));

/* Can the clock have exactly this rate while everything before it stays? */
bool ckc_setup_is_reachable(enum ckc_node_id node_id, int64_t rate);

/*
 * PLL for a clock: one that is off comes first, then one that runs for nobody else. One with an
 * exact rate comes before both. -ENODEV when there is no PLL to take.
 */
int ckc_setup_choose_pll(enum ckc_node_id node_id, int64_t rate, const struct ckc_setup_ops *ops,
                         struct ckc_setup_choice *best);

#endif /* CKC_HOST_SETUP_H */
