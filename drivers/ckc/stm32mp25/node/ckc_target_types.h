/* SPDX-License-Identifier: BSD-3-Clause */
/* STM32MP23/25 node types. */

#ifndef CKC_TARGET_TYPES_H
#define CKC_TARGET_TYPES_H

/* The comment tells what the bit member of struct ckc_clock holds. */
enum ckc_clk_type {
    CKC_CLK_TYPE_FIXED = 0, /* oscillator with a fixed rate */
    CKC_CLK_TYPE_MSI,       /* oscillator with two rates */
    CKC_CLK_TYPE_EXTERNAL,  /* crystal or pin; its rate is told at runtime */
    CKC_CLK_TYPE_LINK,      /* another name of its parent */
    CKC_CLK_TYPE_PLL,
    CKC_CLK_TYPE_CHANNEL,   /* source select, two dividers and a switch; bit: number */
    CKC_CLK_TYPE_DIV,       /* divider; sfr_type: CKC_DIV_* */
    CKC_CLK_TYPE_MUX,       /* source select; sfr_type: CKC_MUX_*; bit: lowest bit */
    CKC_CLK_TYPE_GATE       /* switch of a peripheral; bit: its bit */
};

/* PLL models */
#define CKC_PLL_ID_FRACPLL 0U /* PLL of the RCC */
#define CKC_PLL_ID_CPUPLL  1U /* PLL1, which has registers of its own and no fraction */

/* Layouts of a divider */
#define CKC_DIV_LSMCU 0U /* 1 or 2 */
#define CKC_DIV_APB   1U /* 1, 2, 4, 8 or 16 */
#define CKC_DIV_TIMG  2U /* the divisor of the timers follows from that of their APB */
#define CKC_DIV_RTC   3U /* 1 to 64 */
#define CKC_DIV_CPU1  4U /* 1 or 2, in the SSC */

/* Layouts of a source select */
#define CKC_MUX_1BIT        0U
#define CKC_MUX_2BIT        1U
#define CKC_MUX_MCO         2U /* one bit, with a switch */
#define CKC_MUX_RTC         3U /* two bits that can be set once, with a switch */
#define CKC_MUX_CPU1        4U /* in the SSC */
#define CKC_NUM_MUX_LAYOUTS 5U

#endif /* CKC_TARGET_TYPES_H */
