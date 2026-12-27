// SPDX-License-Identifier: BSD-3-Clause
/* SAMA7G5 register block addresses. */

#include "rst_mmio.h"

const uintptr_t rst_mmio_base[RST_NUM_SFR_BLOCKS] = {
    [RST_RSTC__SFR] = 0xE001D000U,
};
