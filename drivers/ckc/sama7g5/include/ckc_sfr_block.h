/* SPDX-License-Identifier: BSD-3-Clause */
/* SAMA7G5 register blocks of the driver. */

#ifndef CKC_SFR_BLOCK_H
#define CKC_SFR_BLOCK_H

enum ckc_sfr_block_id {
    PMC__SFR = 0, /* power management controller */
    SCKC__SFR,    /* slow clock controller */
    RSTC__SFR,    /* reset controller */

    CKC_NUM_SFR_BLOCKS,
    CKC_INVALID_SFR_BLOCK_ID = 0xFF
};

#endif /* CKC_SFR_BLOCK_H */
