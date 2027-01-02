/* SPDX-License-Identifier: BSD-3-Clause */
/* SAMA7G5 bus views of the registers. */

#ifndef CKC_MMIO_PATH_H
#define CKC_MMIO_PATH_H

/* Bus views */
#define CKC_MMIO_PATH_SYSTEM 0U
#define CKC_NUM_MMIO_PATH    1U

/* Bus view the driver runs on; a build may override it. */
#ifndef CKC_DEFAULT_MMIO_PATH
#define CKC_DEFAULT_MMIO_PATH CKC_MMIO_PATH_SYSTEM
#endif

/* Base address of every register block: E(block, system) */
#define CKC_TARGET_MMIO_BASE_LIST(E) \
    E(PMC__SFR,  0xE0018000U) \
    E(SCKC__SFR, 0xE001D050U) \
    E(RSTC__SFR, 0xE001D000U)

#endif /* CKC_MMIO_PATH_H */
