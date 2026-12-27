/* SPDX-License-Identifier: BSD-3-Clause */
/* SAMA7G5 node types. */

#ifndef CKC_TARGET_TYPES_H
#define CKC_TARGET_TYPES_H

/* The comment tells what the bit member of struct ckc_clock holds. */
enum ckc_clk_type {
    CKC_CLK_TYPE_FIXED = 0, /* oscillator with a fixed rate */
    CKC_CLK_TYPE_EXTERNAL,  /* crystal; its rate is told at runtime */
    CKC_CLK_TYPE_OSC_MUX,   /* TD_SLCK and MAINCK: choice of an oscillator */
    CKC_CLK_TYPE_PLL,       /* PLL and its output to the PMC; bit: PLL ID */
    CKC_CLK_TYPE_PLL_IO,    /* output of a PLL to a pin; bit: PLL ID */
    CKC_CLK_TYPE_FCLK,      /* free-running CPU clock: source select and prescaler */
    CKC_CLK_TYPE_RATIO,     /* CPU clock: FCLK * n / 16 */
    CKC_CLK_TYPE_MDIV,      /* MCK0: divided FCLK */
    CKC_CLK_TYPE_MCK,       /* MCK1, MCK3, MCK4; bit: ID */
    CKC_CLK_TYPE_LINK,      /* MCK2: another name of its parent */
    CKC_CLK_TYPE_PCK,       /* clock output pin; bit: number */
    CKC_CLK_TYPE_GCLK,      /* generic clock of a peripheral; bit: PID; sfr_type: highest rate */
    CKC_CLK_TYPE_GATE       /* bus clock of a peripheral; bit: PID */
};

enum ckc_pll_id {
    CKC_PLL_ID_FRACPLL = 0
};

/* Highest rate of a generic clock: a number of MHz, or one of these */
#define CKC_GCLK_MAX_NONE    0U
#define CKC_GCLK_MAX_MCK1_3  0xFFU /* a third of MCK1 */

#endif /* CKC_TARGET_TYPES_H */
