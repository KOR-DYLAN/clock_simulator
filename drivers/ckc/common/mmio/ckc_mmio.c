// SPDX-License-Identifier: BSD-3-Clause
/*
 * Register block addresses and status waits. A simulation build uses host/ckc_sim_mmio.c
 * instead.
 */

#include "ckc_mmio.h"

/* Read attempts before a status wait gives up */
#define CKC_MMIO_POLL_MAX 1000000U

uintptr_t ckc_mmio_get_base(enum ckc_sfr_block_id block_id)
{
    return ((uint32_t)block_id < (uint32_t)CKC_NUM_SFR_BLOCKS) ? ckc_mmio_base[block_id] : 0U;
}

/* A zero mask means that the register has no status bit. */
int ckc_mmio_poll32(uintptr_t addr, uint32_t mask, uint32_t expected)
{
    int ret = -EBUSY;
    uint32_t val = 0U;
    uint32_t i;

    if (mask == 0U) {
        ret = 0;
    } else {
        ckc_trace_wait(addr, mask, expected);
        for (i = 0U; i < CKC_MMIO_POLL_MAX; i++) {
            val = ckc_mmio_read32_quiet(addr);
            if ((val & mask) == expected) {
                ret = 0;
                break;
            }
        }
        ckc_trace_wait_done(ret, val);
    }

    return ret;
}
