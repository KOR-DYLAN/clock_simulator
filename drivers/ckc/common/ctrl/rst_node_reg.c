// SPDX-License-Identifier: BSD-3-Clause
/* Register access of a reset or a clock mask. */

#include "rst_node_reg.h"
#include "ckc_mmio.h"

uint32_t rst_bit_reg_read(const struct rst_bit *bit)
{
    return ckc_mmio_read32(rst_bit_get_addr(bit));
}

int rst_bit_reg_write(const struct rst_bit *bit, uint32_t val, uint32_t verify_mask)
{
    return ckc_mmio_write32(rst_bit_get_addr(bit), val, verify_mask);
}
