/* SPDX-License-Identifier: BSD-3-Clause */
/* Right of the processor to change a register block. */

#ifndef CKC_ACCESS_H
#define CKC_ACCESS_H

#include <stdint.h>

/**
 * ckc_access_open() - Make sure that the registers of a block can be changed
 * @block_id: Register block, enum ckc_sfr_block_id
 *
 * A chip may protect a block against writes, or give it to one processor at a time. A write would
 * be lost then, without any sign of it. Call the function before the first access of a change. The
 * protection is opened and stays open. Who owns the block is only checked.
 *
 * Return: 0, or -EACCES when the block belongs to another processor or does not open.
 */
int ckc_access_open(uint32_t block_id);

#endif /* CKC_ACCESS_H */
