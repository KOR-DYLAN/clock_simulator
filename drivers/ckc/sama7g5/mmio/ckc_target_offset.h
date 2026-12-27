/* SPDX-License-Identifier: BSD-3-Clause */
/* SAMA7G5 clock registers and their fields. */

#ifndef CKC_TARGET_OFFSET_H
#define CKC_TARGET_OFFSET_H

#include "ckc_bitfield.h"

/* PMC: system clock enable, disable and status. Write 1 to change a clock. */
#define PMC_SCER        0x0000U
#define PMC_SCDR        0x0004U
#define PMC_SCSR        0x0008U
#define PMC_SCSR_PCK(x) BIT(8U + (uint32_t)(x))

/*
 * PMC: PLLs. CTRL0, CTRL1, SSR and ACR are a window to the PLL whose ID was last written to
 * PLL_UPDT. A write to the window reaches the PLL when UPDATE is written with the same ID.
 */
#define PMC_PLL_CTRL0           0x000CU
#define PMC_PLL_CTRL0_DIVPMC    GENMASK(7, 0)
#define PMC_PLL_CTRL0_DIVIO     GENMASK(19, 12)
#define PMC_PLL_CTRL0_ENPLL     BIT(28)
#define PMC_PLL_CTRL0_ENPLLCK   BIT(29)
#define PMC_PLL_CTRL0_ENIOPLLCK BIT(30)
#define PMC_PLL_CTRL0_ENLOCK    BIT(31)
#define PMC_PLL_CTRL1           0x0010U
#define PMC_PLL_CTRL1_FRACR     GENMASK(21, 0)
#define PMC_PLL_CTRL1_MUL       GENMASK(31, 24)
#define PMC_PLL_SSR             0x0014U
#define PMC_PLL_SSR_STEP        GENMASK(15, 0)
#define PMC_PLL_SSR_NSTEP       GENMASK(23, 16)
#define PMC_PLL_SSR_ENSPREAD    BIT(28)
#define PMC_PLL_ACR             0x0018U
#define PMC_PLL_UPDT            0x001CU
#define PMC_PLL_UPDT_ID         GENMASK(3, 0)
#define PMC_PLL_UPDT_UPDATE     BIT(8)
#define PMC_PLL_UPDT_STUPTIM    GENMASK(21, 16)
#define PMC_PLL_ISR0            0x00ECU
#define PMC_PLL_ISR0_LOCK(id)   BIT(id)

/* PMC: main oscillators. A write without the key has no effect; the key reads 0. */
#define CKGR_MOR            0x0020U
#define CKGR_MOR_MOSCXTEN   BIT(0)
#define CKGR_MOR_ULP1       BIT(2)
#define CKGR_MOR_MOSCRCEN   BIT(3)
#define CKGR_MOR_ULP2       BIT(7)
#define CKGR_MOR_MOSCXTST   GENMASK(15, 8)
#define CKGR_MOR_KEY        GENMASK(23, 16)
#define CKGR_MOR_KEY_PASSWD 0x37U
#define CKGR_MOR_MOSCSEL    BIT(24)
#define CKGR_MOR_CFDEN      BIT(25)

/* PMC: CPU clock and MCK0. Only one of the three fields may change in a write. */
#define PMC_CPU_CKR         0x0028U
#define PMC_CPU_CKR_CSS     GENMASK(1, 0)
#define PMC_CPU_CKR_PRES    GENMASK(6, 4)
#define PMC_CPU_CKR_MDIV    GENMASK(10, 8)
#define PMC_CPU_RATIO       0x002CU
#define PMC_CPU_RATIO_RATIO GENMASK(3, 0)

/* PMC: MCK1 to MCK4. ID selects the clock; CMD = 0 selects it for reading only. */
#define PMC_MCR     0x0030U
#define PMC_MCR_ID  GENMASK(3, 0)
#define PMC_MCR_CMD BIT(7)
#define PMC_MCR_DIV GENMASK(10, 8)
#define PMC_MCR_CSS GENMASK(20, 16)
#define PMC_MCR_EN  BIT(28)

/* PMC: programmable clock outputs */
#define PMC_PCK(x)   (0x0040U + (4U * (uint32_t)(x)))
#define PMC_PCK_CSS  GENMASK(4, 0)
#define PMC_PCK_PRES GENMASK(15, 8)

/* PMC: status */
#define PMC_SR           0x0068U
#define PMC_SR_MOSCXTS   BIT(0)
#define PMC_SR_MCKRDY    BIT(3)
#define PMC_SR_PCKRDY(x) BIT(8U + (uint32_t)(x))
#define PMC_SR_MOSCSELS  BIT(16)
#define PMC_SR_MOSCRCS   BIT(17)
#define PMC_SR_GCLKRDY   BIT(24)
#define PMC_SR_MCKXRDY   BIT(26)

/* PMC: bus clock and generic clock of a peripheral. PID and CMD work as ID and CMD of PMC_MCR. */
#define PMC_PCR         0x0088U
#define PMC_PCR_PID     GENMASK(6, 0)
#define PMC_PCR_GCLKCSS GENMASK(12, 8)
#define PMC_PCR_GCLKDIV GENMASK(27, 20)
#define PMC_PCR_EN      BIT(28)
#define PMC_PCR_GCLKEN  BIT(29)
#define PMC_PCR_CMD     BIT(31)

/* SCKC */
#define SCKC_CR           0x0000U
#define SCKC_CR_TD_OSCSEL BIT(24)

#endif /* CKC_TARGET_OFFSET_H */
