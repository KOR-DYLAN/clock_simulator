/* SPDX-License-Identifier: BSD-3-Clause */
/* STM32MP23/25 fractional PLL: limits from the reference manual, rates in Hz. */

#ifndef CKC_TARGET_PLL_SPEC_H
#define CKC_TARGET_PLL_SPEC_H

/* Reference clock. A fraction or the spread spectrum needs a faster one. */
#define CKC_PLL_REF_MIN      5000000LL
#define CKC_PLL_FRAC_REF_MIN 10000000LL

#define CKC_PLL_VCO_MIN 800000000LL
#define CKC_PLL_VCO_MAX 3200000000LL

#define CKC_PLL_REFDIV_MAX  63
#define CKC_PLL_POSTDIV_MAX 7

/* Feedback divider, without and with a fraction */
#define CKC_PLL_FBDIV_MIN      16
#define CKC_PLL_FBDIV_MAX      640
#define CKC_PLL_FRAC_FBDIV_MIN 20
#define CKC_PLL_FRAC_FBDIV_MAX 320

#define CKC_PLL_FRAC_BITS 24U
#define CKC_PLL_FRAC_MAX  ((1LL << CKC_PLL_FRAC_BITS) - 1)

/* Time in reset before a start; the manual asks for it with the spread spectrum */
#define CKC_PLL_RESET_US 1U

/* A few cycles of the slowest clock behind the reference divider, 16 MHz / 63 */
#define CKC_PLL_CYCLES_US 10U

/*
 * Spread spectrum: the depth is SPREAD * 0.1 %, one period takes 128 * DIVVAL cycles behind the
 * reference divider. The modulation frequency may not exceed 1 / 200 of these cycles, or of 50 MHz.
 */
#define CKC_PLL_SPREAD_MAX       31
#define CKC_PLL_SPREAD_DIV_MAX   15
#define CKC_PLL_SPREAD_POINTS    128
#define CKC_PLL_SPREAD_MIN_RATIO 200
#define CKC_PLL_SPREAD_PFD_MAX   50000000LL
#define CKC_PLL_SPREAD_FREQ      30000 /* modulation frequency the driver aims at */

#endif /* CKC_TARGET_PLL_SPEC_H */
