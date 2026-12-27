/* SPDX-License-Identifier: BSD-3-Clause */
/* STM32MP23/25 backup domain, which holds the slow oscillators. */

#ifndef CKC_TARGET_OSC_H
#define CKC_TARGET_OSC_H

#include "ckc_osc.h"

/*
 * Change RCC_BDCR. -EIO when the write had no effect, because the backup domain is write-protected
 * or another CPU owns the register.
 */
int ckc_bdcr_modify(uint32_t clear, uint32_t set);

#endif /* CKC_TARGET_OSC_H */
