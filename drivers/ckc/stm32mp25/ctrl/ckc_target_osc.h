/* SPDX-License-Identifier: BSD-3-Clause */
/* STM32MP23/25 oscillators and clock inputs. */

#ifndef CKC_TARGET_OSC_H
#define CKC_TARGET_OSC_H

#include "ckc_clock.h"

/* FIXED, MSI and EXTERNAL nodes, for all functions here */
bool ckc_clock_is_osc(const struct ckc_clock *clk);

/* Rate while the oscillator is on */
int64_t ckc_osc_get_rate(const struct ckc_clock *clk);

/* An external clock is told its rate; the MSI changes between its two rates. */
int ckc_osc_set_rate(const struct ckc_clock *clk, int64_t rate);

int ckc_osc_set_enable(const struct ckc_clock *clk, bool enable);

/* The input pins have no switch and report enabled. */
bool ckc_osc_get_enable(const struct ckc_clock *clk);

/*
 * Change RCC_BDCR. -EIO when the write had no effect, because the backup domain is write-protected
 * or another CPU owns the register.
 */
int ckc_bdcr_modify(uint32_t clear, uint32_t set);

#endif /* CKC_TARGET_OSC_H */
