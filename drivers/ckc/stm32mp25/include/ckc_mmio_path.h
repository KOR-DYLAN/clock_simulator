/* SPDX-License-Identifier: BSD-3-Clause */
/* STM32MP23/25 bus views of the clock registers. */

#ifndef CKC_MMIO_PATH_H
#define CKC_MMIO_PATH_H

/* Bus views */
#define CKC_MMIO_PATH_SYSTEM 0U /* CPU1, and non-secure code of CPU2 */
#define CKC_MMIO_PATH_SECURE 1U /* secure alias, for secure code of CPU2 (Cortex-M33) */
#define CKC_NUM_MMIO_PATH    2U

/* Bus view the driver runs on; a build may override it. */
#ifndef CKC_DEFAULT_MMIO_PATH
#define CKC_DEFAULT_MMIO_PATH CKC_MMIO_PATH_SYSTEM
#endif

/* Base address of every register block: E(block, system, secure) */
#define CKC_TARGET_MMIO_BASE_LIST(E) \
    E(RCC__SFR, 0x44200000U, 0x54200000U) \
    E(SSC__SFR, 0x48800000U, 0x58800000U)

#endif /* CKC_MMIO_PATH_H */
