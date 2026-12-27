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
    CKC_CLK_TYPE_DIV,       /* divider; sfr_type: enum ckc_div_layout */
    CKC_CLK_TYPE_MUX,       /* source select; sfr_type: enum ckc_mux_layout; bit: lowest bit */
    CKC_CLK_TYPE_GATE       /* switch of a peripheral; bit: its bit */
};

enum ckc_pll_id {
    CKC_PLL_ID_FRACPLL = 0, /* PLL of the RCC */
    CKC_PLL_ID_CPUPLL       /* PLL1, which has registers of its own and no fraction */
};

enum ckc_div_layout {
    CKC_DIV_LSMCU = 0, /* 1 or 2 */
    CKC_DIV_APB,       /* 1, 2, 4, 8 or 16 */
    CKC_DIV_TIMG,      /* the divisor of the timers follows from that of their APB */
    CKC_DIV_RTC,       /* 1 to 64 */
    CKC_DIV_CPU1       /* 1 or 2, in the SSC */
};

enum ckc_mux_layout {
    CKC_MUX_1BIT = 0,
    CKC_MUX_2BIT,
    CKC_MUX_MCO, /* one bit, with a switch */
    CKC_MUX_RTC, /* two bits that can be set once, with a switch */
    CKC_MUX_CPU1 /* in the SSC */
};

#endif /* CKC_TARGET_TYPES_H */
