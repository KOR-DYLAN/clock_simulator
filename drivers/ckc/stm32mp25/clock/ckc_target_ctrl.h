/* SPDX-License-Identifier: BSD-3-Clause */
/* STM32MP23/25 channels. */

#ifndef CKC_TARGET_CTRL_H
#define CKC_TARGET_CTRL_H

#include "ckc_ctrl.h"
#include "ckc_target_offset.h"

/* Highest rates in MHz, by channel number; ckc_target_node.c */
extern const uint16_t ckc_channel_max_mhz[CKC_NUM_CHANNELS];

#endif /* CKC_TARGET_CTRL_H */
