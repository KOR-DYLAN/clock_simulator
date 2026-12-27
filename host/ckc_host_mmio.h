/* SPDX-License-Identifier: BSD-3-Clause */
/* Register block addresses and sizes for the host tools. */

#ifndef CKC_HOST_MMIO_H
#define CKC_HOST_MMIO_H

#include "ckc_mmio.h"
#include "ckc_mmio_path.h"

/* Address of a block on a bus view, or 0 for an unknown block or view */
uintptr_t ckc_mmio_get_phys(enum ckc_sfr_block_id block_id, enum ckc_mmio_path path);

/* Bytes from the block base to the end of its last register, or 0 for an unknown block */
uint32_t ckc_mmio_get_size(enum ckc_sfr_block_id block_id);

#endif /* CKC_HOST_MMIO_H */
