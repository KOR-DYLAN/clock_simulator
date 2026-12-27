// SPDX-License-Identifier: BSD-3-Clause
/* STM32MP23/25 register block addresses. */

#include "rst_mmio.h"

/* Secure code of CPU2 (Cortex-M33) needs the secure alias, 0x54200000. */
#ifndef RST_RCC_BASE
#define RST_RCC_BASE 0x44200000U
#endif

const uintptr_t rst_mmio_base[RST_NUM_SFR_BLOCKS] = {
    [RST_RCC__SFR] = RST_RCC_BASE,
};
