/* SPDX-License-Identifier: BSD-3-Clause */
/* STM32MP23/25 register blocks of the reset driver. */

#ifndef RST_SFR_BLOCK_H
#define RST_SFR_BLOCK_H

enum rst_sfr_block_id {
    RST_RCC__SFR = 0, /* reset and clock control */

    RST_NUM_SFR_BLOCKS,
    RST_INVALID_SFR_BLOCK_ID = 0xFF
};

#endif /* RST_SFR_BLOCK_H */
