/* SPDX-License-Identifier: BSD-3-Clause */
/* Register access of a reset node. A chip with a special reset register has its own source file. */

#ifndef RST_NODE_REG_H
#define RST_NODE_REG_H

#include "rst_node_table.h"

/* Address of the register block of a node, or 0 when the build has none; rst_core.c */
uintptr_t rst_node_get_base(const struct rst_node *node);

/**
 * rst_node_reg_read() - Get the value of the reset register
 * @node: Reset node
 *
 * Return: Register with the bits as they are written.
 */
uint32_t rst_node_reg_read(const struct rst_node *node);

/**
 * rst_node_reg_write() - Set the value of the reset register
 * @node: Reset node
 * @val: New value
 * @verify_mask: Bits to read back with CONFIG_MMIO_READBACK
 *
 * Call it with the lock held.
 *
 * Return: 0, or -EIO when a bit of @verify_mask does not read back as written.
 */
int rst_node_reg_write(const struct rst_node *node, uint32_t val, uint32_t verify_mask);

#endif /* RST_NODE_REG_H */
