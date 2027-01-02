/* SPDX-License-Identifier: BSD-3-Clause */
/* SAMA7G5 choice of an oscillator. */

#ifndef CKC_TARGET_OSC_H
#define CKC_TARGET_OSC_H

#include "ckc_osc.h"

/* OSC_MUX nodes, TD_SLCK and MAINCK. The oscillator has to be on. */
int ckc_osc_set_select(const struct ckc_clock *clk, uint32_t sel);
uint32_t ckc_osc_get_select(const struct ckc_clock *clk);

#endif /* CKC_TARGET_OSC_H */
