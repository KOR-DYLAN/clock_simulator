// SPDX-License-Identifier: BSD-3-Clause
/* Reset register blocks held in RAM: takes the place of rst_mmio.c in a simulation build. */

#include "rst_mmio.h"
#include "rst_host_target.h"

/* One word array per block; the word type also gives the alignment registers need. */
#define RST_SIM_REGION(_block, _size)       static uint32_t rst_sim_##_block[(_size) / 4U];
#define RST_SIM_REGION_ENTRY(_block, _size) [(_block)] = rst_sim_##_block,

RST_HOST_SFR_BLOCK_LIST(RST_SIM_REGION)

static uint32_t *const rst_sim_regions[RST_NUM_SFR_BLOCKS] = { RST_HOST_SFR_BLOCK_LIST(
    RST_SIM_REGION_ENTRY) };

uintptr_t rst_mmio_get_base(enum rst_sfr_block_id block_id)
{
    return (uint32_t)block_id < RST_NUM_SFR_BLOCKS
               ? (uintptr_t)(rst_sim_regions[(uint32_t)block_id])
               : 0;
}
