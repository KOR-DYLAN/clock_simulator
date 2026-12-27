// SPDX-License-Identifier: BSD-3-Clause
/* SAMA7G5 register block addresses. */

#include "ckc_mmio.h"
#include "ckc_mmio_path.h"

#define CKC_MMIO_BASE(_block, _system) [_block] = (_system),

const uintptr_t ckc_mmio_base[CKC_NUM_SFR_BLOCKS] = {
    CKC_TARGET_MMIO_BASE_LIST(CKC_MMIO_BASE)
};
