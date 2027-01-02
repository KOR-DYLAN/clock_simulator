// SPDX-License-Identifier: BSD-3-Clause
/* Register access of a reset node. */

#include "rst_node_reg.h"
#include "ckc_mmio.h"

uint32_t rst_node_reg_read(const struct rst_node *node)
{
    return ckc_mmio_read32(rst_node_get_base(node) + node->offset);
}

int rst_node_reg_write(const struct rst_node *node, uint32_t val, uint32_t verify_mask)
{
    return ckc_mmio_write32(rst_node_get_base(node) + node->offset, val, verify_mask);
}
