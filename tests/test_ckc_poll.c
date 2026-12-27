// SPDX-License-Identifier: BSD-3-Clause
/* Status wait of the board build, which the simulation replaces. */

#include "ckc_mmio.h"
#include "test.h"

int main(void)
{
    static volatile uint32_t reg;
    uintptr_t addr = (uintptr_t)&reg;

    /* a status that never comes ends the wait */
    reg = 0x0F;
    CHECK_EQ(ckc_mmio_poll32(addr, 0x10, 0x10), -EBUSY);
    CHECK_EQ(ckc_mmio_poll32(addr, 0x01, 0), -EBUSY);
    /* every bit of the mask counts */
    CHECK_EQ(ckc_mmio_poll32(addr, 0x18, 0x18), -EBUSY);

    CHECK_EQ(ckc_mmio_poll32(addr, 0x01, 0x01), 0);
    CHECK_EQ(ckc_mmio_poll32(addr, 0x10, 0), 0);
    CHECK_EQ(ckc_mmio_poll32(addr, 0x18, 0x08), 0);

    /* no status bit: no access, so not even the address matters */
    CHECK_EQ(ckc_mmio_poll32(0, 0, 0), 0);

    CHECK_EQ(reg, 0x0F);

    return test_result();
}
