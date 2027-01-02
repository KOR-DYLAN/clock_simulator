/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Register access of a reset or a clock mask. A chip with a special reset register has its own
 * source file.
 */

#ifndef RST_NODE_REG_H
#define RST_NODE_REG_H

#include "rst_node_table.h"

/* Address of the register, or 0 when the module has no such bit or the build no such block */
uintptr_t rst_bit_get_addr(const struct rst_bit *bit);

/* Tells whether the bit asserts the reset or masks the clock. -ENOENT for NULL */
int rst_bit_get(const struct rst_bit *bit, bool *active);

/**
 * rst_bit_reg_read() - Get the value of the register
 * @bit: Reset or clock mask with an address
 *
 * Return: Register with the bits as they are written.
 */
uint32_t rst_bit_reg_read(const struct rst_bit *bit);

/**
 * rst_bit_reg_write() - Set the value of the register
 * @bit: Reset or clock mask with an address
 * @val: New value
 * @verify_mask: Bits to read back with CONFIG_MMIO_READBACK
 *
 * Call it with the lock held.
 *
 * Return: 0, or -EIO when a bit of @verify_mask does not read back as written.
 */
int rst_bit_reg_write(const struct rst_bit *bit, uint32_t val, uint32_t verify_mask);

#endif /* RST_NODE_REG_H */
