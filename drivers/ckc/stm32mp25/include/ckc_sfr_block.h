/* SPDX-License-Identifier: BSD-3-Clause */
/* STM32MP23/25 register blocks of the clock driver. */

#ifndef CKC_SFR_BLOCK_H
#define CKC_SFR_BLOCK_H

enum ckc_sfr_block_id {
    RCC__SFR = 0, /* reset and clock control */
    SSC__SFR,     /* control of the CPU1 subsystem: PLL1 and the CPU1 clock */

    CKC_NUM_SFR_BLOCKS,
    CKC_INVALID_SFR_BLOCK_ID = 0xFF
};

#endif /* CKC_SFR_BLOCK_H */
