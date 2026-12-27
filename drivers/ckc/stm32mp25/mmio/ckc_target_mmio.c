// SPDX-License-Identifier: BSD-3-Clause
/* STM32MP23/25 register block addresses. */

#include "ckc_mmio.h"
#include "ckc_mmio_path.h"

#if CKC_DEFAULT_MMIO_PATH == CKC_MMIO_PATH_SECURE
#define CKC_MMIO_BASE(_block, _system, _secure) [_block] = (_secure),
#else
#define CKC_MMIO_BASE(_block, _system, _secure) [_block] = (_system),
#endif

const uintptr_t ckc_mmio_base[CKC_NUM_SFR_BLOCKS] = {
    CKC_TARGET_MMIO_BASE_LIST(CKC_MMIO_BASE)
};
