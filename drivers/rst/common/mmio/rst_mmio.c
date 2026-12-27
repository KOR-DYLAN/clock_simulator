// SPDX-License-Identifier: BSD-3-Clause
/* Register block addresses. A simulation build uses host/rst_sim_mmio.c instead. */

#include "rst_mmio.h"

uintptr_t rst_mmio_get_base(enum rst_sfr_block_id block_id)
{
    return ((uint32_t)block_id < (uint32_t)RST_NUM_SFR_BLOCKS) ? rst_mmio_base[block_id] : 0U;
}
