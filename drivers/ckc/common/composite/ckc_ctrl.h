/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Clocks that select a source, divide it, switch it, or any of these.
 *
 * common/composite/ckc_target.c knows the tree and finds rates, common/composite/ckc_choice.c
 * chooses a source and a divisor and checks the limits. <chipset>/clock/ckc_target_ctrl.c knows
 * the registers.
 */

#ifndef CKC_CTRL_H
#define CKC_CTRL_H

#include "ckc_clock.h"

/* State of such a clock */
struct ckc_ctrl {
    uint32_t sel; /* source select; 0 for a clock with one parent */
    uint32_t div; /* divisor; 1 without a divider, 0 for a reserved register value */
    bool en;      /* true for a clock without a switch */
};

/* Source and divisor for a rate */
struct ckc_ctrl_choice {
    uint32_t sel;
    uint32_t div;
    int64_t src_rate;
    int64_t rate;
};

/* common/composite/ckc_target.c */

/* Rate of a clock for one that takes it: 0 while it, or anything before it, is off */
int64_t ckc_clock_get_rate_for(const struct ckc_clock *clk, const struct ckc_clock *user);

/* The same for a source of clk, which may be a PLL as well */
int64_t ckc_clock_get_source_rate(const struct ckc_clock *clk, uint32_t sel);

/* Is the clock high for half of its cycle? By its dividers only: a PLL and an oscillator are. */
bool ckc_clock_has_even_duty(const struct ckc_clock *clk);

/* common/composite/ckc_choice.c */

/* Can the hardware divide by div? */
bool ckc_ctrl_can_divide(const struct ckc_clock *clk, uint32_t div);

/* Smallest divisor of the clock that brings src_rate down to rate, or 0 */
uint32_t ckc_ctrl_find_div(const struct ckc_clock *clk, int64_t src_rate, int64_t rate);

/*
 * The same for the flags of a rate request, CKC_RATE_F_*: with CKC_RATE_F_EVEN_DIV, div or the next
 * larger one that keeps the duty cycle at one half, or 0. src_even tells it about the source.
 */
uint32_t ckc_ctrl_keep_duty(const struct ckc_clock *clk, uint32_t div, bool src_even,
                            uint32_t flags);

/* Source and divisor for a rate; flags are CKC_RATE_F_*, and ctrl becomes the current state */
int ckc_ctrl_find_rate(const struct ckc_clock *clk, int64_t rate, uint32_t flags,
                       struct ckc_ctrl *ctrl, struct ckc_ctrl_choice *choice);

/* Divisor for a clock that moves to a source with src_rate */
uint32_t ckc_ctrl_find_mux_div(const struct ckc_clock *clk, const struct ckc_ctrl *old,
                               int64_t src_rate);

/* Write a choice of ckc_ctrl_find_rate(), unless it is the current state */
int ckc_ctrl_change(const struct ckc_clock *clk, const struct ckc_ctrl *old,
                    const struct ckc_ctrl_choice *choice);

/* Find a rate with the functions above, and set it */
int ckc_ctrl_determine_rate(const struct ckc_clock *clk, struct ckc_rate_request *request,
                            uint32_t flags);
int ckc_ctrl_set_rate(const struct ckc_clock *clk, int64_t rate, uint32_t flags);

/* Write another choice: gets its rate and checks it against the limit of the clock */
int ckc_ctrl_change_checked(const struct ckc_clock *clk, const struct ckc_ctrl *old,
                            struct ckc_ctrl_choice *choice);

/* <chipset>/clock/ckc_target_ctrl.c */

/* For all functions below, except ckc_periph_*() */
bool ckc_clock_is_ctrl(const struct ckc_clock *clk);

bool ckc_ctrl_has_divider(const struct ckc_clock *clk);
bool ckc_ctrl_has_switch(const struct ckc_clock *clk);

void ckc_ctrl_read(const struct ckc_clock *clk, struct ckc_ctrl *ctrl);

/* Rate that the clock gets from a PLL; 0 while the PLL is off */
int64_t ckc_ctrl_get_pll_rate(const struct ckc_clock *clk, const struct ckc_clock *pll);

/* INT64_MAX when there is no limit */
int64_t ckc_ctrl_get_max_rate(const struct ckc_clock *clk);

uint32_t ckc_ctrl_get_max_div(const struct ckc_clock *clk);

/* Smallest divisor of the hardware that is not below div; div is from 1 to the largest divisor */
uint32_t ckc_ctrl_round_div(const struct ckc_clock *clk, uint32_t div);

/* Write a source and divisor that were checked and are not both the old ones. */
int ckc_ctrl_set(const struct ckc_clock *clk, const struct ckc_ctrl *old,
                 const struct ckc_ctrl_choice *choice);

/* Turn the switch of a clock that has one, from the state in old. */
int ckc_ctrl_set_enable(const struct ckc_clock *clk, const struct ckc_ctrl *old, bool enable);

/* Switch of a peripheral: a CKC_CLK_TYPE_GATE node */
int ckc_periph_set_enable(const struct ckc_clock *clk, bool enable);
bool ckc_periph_get_enable(const struct ckc_clock *clk);

#endif /* CKC_CTRL_H */
