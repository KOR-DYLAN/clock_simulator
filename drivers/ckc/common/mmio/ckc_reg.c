// SPDX-License-Identifier: BSD-3-Clause
/* Register changes that keep the other bits. */

#include "ckc_reg.h"
#include "ckc_bitfield.h"
#include "ckc_core.h"
#include "ckc_mmio.h"

int ckc_reg_modify(uintptr_t addr, uint32_t clear, uint32_t set)
{
    int ret;

    ckc_lock();
    ret = ckc_mmio_write32(addr, (ckc_mmio_read32(addr) & ~clear) | set, clear | set);
    ckc_unlock();

    return ret;
}

int ckc_reg_update(uintptr_t addr, uint32_t clear, uint32_t set, uint32_t busy)
{
    int ret;

    ret = ckc_mmio_poll32(addr, busy, 0U);
    if (ret == 0) {
        ret = ckc_reg_modify(addr, clear, set);
    }
    if (ret == 0) {
        ret = ckc_mmio_poll32(addr, busy, 0U);
    }

    return ret;
}

int ckc_reg_set_field(uintptr_t addr, uint32_t mask, uint32_t val, uint32_t busy)
{
    int ret = -ERANGE;

    if (val <= ckc_field_get(mask, mask)) {
        ret = ckc_reg_update(addr, mask, ckc_field_prep(mask, val), busy);
    }

    return ret;
}
