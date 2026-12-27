/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Nodes that tell their own rate; <chipset>/ctrl/ckc_target_osc.c
 *
 * These are the oscillators and clock inputs, where the way from a node to its source ends. A
 * chipset may add a node whose rate is not that of its source divided by a whole number.
 */

#ifndef CKC_OSC_H
#define CKC_OSC_H

#include "ckc_clock.h"

/* Give the external clocks the rate they have on the usual board. */
void ckc_osc_init(void);

/* For all functions below */
bool ckc_clock_is_osc(const struct ckc_clock *clk);

/* Rate while the oscillator is on */
int64_t ckc_osc_get_rate(const struct ckc_clock *clk);

/*
 * Replace rate with the one ckc_osc_set_rate() would set. -ENOENT for a fixed rate, -ERANGE when
 * the clock cannot have it; 0 Hz tells that an external clock is not there.
 */
int ckc_osc_round_rate(const struct ckc_clock *clk, int64_t *rate);
int ckc_osc_set_rate(const struct ckc_clock *clk, int64_t rate);

/* -ENOENT for an oscillator without a switch, which reports enabled */
int ckc_osc_set_enable(const struct ckc_clock *clk, bool enable);
bool ckc_osc_get_enable(const struct ckc_clock *clk);

#endif /* CKC_OSC_H */
