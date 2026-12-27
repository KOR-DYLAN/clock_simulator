/* SPDX-License-Identifier: BSD-3-Clause */
/* STM32MP23/25 clocks that select a source, divide it or both, and the peripheral switches. */

#ifndef CKC_TARGET_CTRL_H
#define CKC_TARGET_CTRL_H

#include "ckc_clock.h"
#include "ckc_target_offset.h"

/* State of such a clock */
struct ckc_ctrl {
    uint32_t sel; /* source select; 0 for a clock with one parent */
    uint32_t div; /* divisor; 0 for a reserved register value, 1 for a clock without a divider */
    bool en;      /* true for a clock without a switch */
};

/* Source and divisor for a rate */
struct ckc_ctrl_choice {
    uint32_t sel;
    uint32_t div;
    int64_t src_rate;
    int64_t rate;
};

/* Highest rates in MHz, by channel number; ckc_target_node.c */
extern const uint16_t ckc_channel_max_mhz[CKC_NUM_CHANNELS];

/* CHANNEL, DIV and MUX nodes, for all functions here */
bool ckc_clock_is_ctrl(const struct ckc_clock *clk);

void ckc_ctrl_read(const struct ckc_clock *clk, struct ckc_ctrl *ctrl);

/* Rate of a source for the clock; 0 while it is off or when there is none */
int64_t ckc_ctrl_get_source_rate(const struct ckc_clock *clk, uint32_t sel);

/* INT64_MAX when the manual has no limit */
int64_t ckc_ctrl_get_max_rate(const struct ckc_clock *clk);

/* Can the hardware divide by div? */
bool ckc_ctrl_has_div(const struct ckc_clock *clk, uint32_t div);
uint32_t ckc_ctrl_get_max_div(const struct ckc_clock *clk);

/* Highest rate not above the requested one and the limit of the clock */
int ckc_ctrl_find_rate(const struct ckc_clock *clk, int64_t rate, uint32_t flags,
                       struct ckc_ctrl_choice *choice);

/* -EPERM when the clock would be too fast, -ENODEV when the new source is off */
int ckc_ctrl_set(const struct ckc_clock *clk, uint32_t sel, uint32_t div);

/* -ENOENT for a clock without a switch */
int ckc_ctrl_set_enable(const struct ckc_clock *clk, bool enable);

/* Peripheral switch: a GATE node */
int ckc_periph_set_enable(const struct ckc_clock *clk, bool enable);
bool ckc_periph_get_enable(const struct ckc_clock *clk);

#endif /* CKC_TARGET_CTRL_H */
