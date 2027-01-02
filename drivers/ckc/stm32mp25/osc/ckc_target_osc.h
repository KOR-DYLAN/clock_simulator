/* SPDX-License-Identifier: BSD-3-Clause */
/* STM32MP23/25 registers of the RCC, and its backup domain, which holds the slow oscillators. */

#ifndef CKC_TARGET_OSC_H
#define CKC_TARGET_OSC_H

#include "ckc_mmio.h"
#include "ckc_osc.h"

static inline uintptr_t ckc_rcc_addr(uint32_t offset)
{
    return ckc_mmio_get_base(RCC__SFR) + offset;
}

/*
 * Change RCC_BDCR. -EIO when the write had no effect, because the backup domain is write-protected
 * or another CPU owns the register.
 */
int ckc_bdcr_modify(uint32_t clear, uint32_t set);

#endif /* CKC_TARGET_OSC_H */
