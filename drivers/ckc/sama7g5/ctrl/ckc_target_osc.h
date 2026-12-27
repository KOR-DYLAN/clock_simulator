/* SPDX-License-Identifier: BSD-3-Clause */
/* SAMA7G5 oscillators and the choice between them. */

#ifndef CKC_TARGET_OSC_H
#define CKC_TARGET_OSC_H

#include "ckc_clock.h"

/* FIXED, EXTERNAL and OSC_MUX nodes, for all functions here */
bool ckc_clock_is_osc(const struct ckc_clock *clk);

/* Rate of the oscillator, or the selected one, while it is on */
int64_t ckc_osc_get_rate(const struct ckc_clock *clk);

/* 0 while the oscillator is off */
int64_t ckc_osc_get_running_rate(const struct ckc_clock *clk);

/* -ERANGE when the rate is no main crystal; 0 tells that there is none. */
int ckc_osc_set_rate(const struct ckc_clock *clk, int64_t rate);

/* -ENOENT for an oscillator that has no switch */
int ckc_osc_set_enable(const struct ckc_clock *clk, bool enable);
bool ckc_osc_get_enable(const struct ckc_clock *clk);

/* OSC_MUX nodes. -ENODEV when the oscillator is off. */
int ckc_osc_set_select(const struct ckc_clock *clk, uint32_t sel);
uint32_t ckc_osc_get_select(const struct ckc_clock *clk);

#endif /* CKC_TARGET_OSC_H */
