/* SPDX-License-Identifier: BSD-3-Clause */
/* SAMA7G5 fractional PLL: limits from the electrical characteristics, rates in Hz. */

#ifndef CKC_TARGET_PLL_SPEC_H
#define CKC_TARGET_PLL_SPEC_H

#define CKC_NUM_PLLS 7U

#define CKC_PLL_REF_MIN  10000000LL
#define CKC_PLL_REF_MAX  50000000LL

/*
 * The electrical characteristics end at 1000 MHz, but the DDR PLL could not reach the 533 MHz the
 * data sheet starts it with then. The PMC chapter tells 1200 MHz.
 */
#define CKC_PLL_CORE_MIN 600000000LL
#define CKC_PLL_CORE_MAX 1200000000LL

/* Highest output to the PMC, by PLL ID, and to the AUDIOCLK pin */
#define CKC_PLL_CPU_MAX   1000000000LL
#define CKC_PLL_SYS_MAX   416000000LL
#define CKC_PLL_DDR_MAX   533000000LL
#define CKC_PLL_IMG_MAX   266000000LL
#define CKC_PLL_BAUD_MAX  208000000LL
#define CKC_PLL_AUDIO_MAX 200000000LL
#define CKC_PLL_ETH_MAX   125000000LL
#define CKC_PLL_IO_MAX    100000000LL

#define CKC_PLL_MUL_MAX   256U
#define CKC_PLL_DIV_MAX   256
#define CKC_PLL_FRAC_ONE  4194304LL /* 2^22 */
#define CKC_PLL_FRAC_MAX  (CKC_PLL_FRAC_ONE - 1)

/* Start-up time, and the value the data sheet recommends for PMC_PLL_ACR */
#define CKC_PLL_START_US 50U
#define CKC_PLL_ACR_VAL  0x00070010U

/* Spread spectrum: a step changes the fraction by 64 * STEP and lasts one reference cycle. */
#define CKC_PLL_SPREAD_UNIT      64
#define CKC_PLL_SPREAD_STEP_MAX  0xFFFF
#define CKC_PLL_SPREAD_NSTEP_MAX 0xFF
#define CKC_PLL_SPREAD_FREQ      30000 /* modulation frequency the driver aims at */

#endif /* CKC_TARGET_PLL_SPEC_H */
