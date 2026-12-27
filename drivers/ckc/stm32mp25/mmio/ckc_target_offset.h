/* SPDX-License-Identifier: BSD-3-Clause */
/* STM32MP23/25 clock registers and their fields. */

#ifndef CKC_TARGET_OFFSET_H
#define CKC_TARGET_OFFSET_H

#include "ckc_bitfield.h"

/* RCC: backup domain. Written only while DBD3P = 1 in PWR_BDCR1. */
#define RCC_BDCR             0x0440U
#define RCC_BDCR_LSEON       BIT(0)
#define RCC_BDCR_LSERDY      BIT(2)
#define RCC_BDCR_LSION       BIT(9)
#define RCC_BDCR_LSIRDY      BIT(10)
#define RCC_BDCR_RTCSRC      GENMASK(17, 16) /* takes one write after a reset of the domain */
#define RCC_BDCR_RTCCKEN     BIT(20)
#define RCC_BDCR_MSIFREQSEL  BIT(24)

/* RCC: D3 domain */
#define RCC_D3DCR            0x0444U
#define RCC_D3DCR_MSION      BIT(0)
#define RCC_D3DCR_MSIRDY     BIT(2)
#define RCC_D3DCR_D3PERCKSEL GENMASK(17, 16)

/* RCC: clock output pins */
#define RCC_MCO1CFGR         0x0494U
#define RCC_MCO2CFGR         0x0498U
#define RCC_MCOCFGR_SEL      BIT(0)
#define RCC_MCOCFGR_ON       BIT(8)

/* RCC: oscillators. Write 1 to change a bit; both registers read back the state. */
#define RCC_OCENSETR         0x049CU
#define RCC_OCENCLRR         0x04A0U
#define RCC_OCEN_HSION       BIT(0)
#define RCC_OCEN_HSEON       BIT(8)
#define RCC_OCRDYR           0x04A4U
#define RCC_OCRDYR_HSIRDY    BIT(0)
#define RCC_OCRDYR_HSERDY    BIT(8)

/* RCC: bus dividers. The ready bit goes to 0 while a new value is taken over. */
#define RCC_RTCDIVR          0x04B0U
#define RCC_RTCDIVR_RTCDIV   GENMASK(5, 0)
#define RCC_APB1DIVR         0x04B4U
#define RCC_APB2DIVR         0x04B8U
#define RCC_APB3DIVR         0x04BCU
#define RCC_APB4DIVR         0x04C0U
#define RCC_APBDBGDIVR       0x04C4U
#define RCC_APBDIVR_DIV      GENMASK(2, 0)
#define RCC_TIMG1PRER        0x04C8U
#define RCC_TIMG2PRER        0x04CCU
#define RCC_TIMGPRER_PRE     BIT(0)
#define RCC_LSMCUDIVR        0x04D0U
#define RCC_LSMCUDIVR_DIV    BIT(0)
#define RCC_DIVR_RDY         BIT(31) /* in all of them but RCC_RTCDIVR */

/* RCC: PLL2 to PLL8 */
#define RCC_PLL_CFGR1(n)      ((((n) < 4) ? 0x0540U : 0x12C0U) + (0x28U * (uint32_t)(n)))
#define RCC_PLLCFGR1_SSMODRST BIT(0)
#define RCC_PLLCFGR1_PLLEN    BIT(8)
#define RCC_PLLCFGR1_PLLRDY   BIT(24)
#define RCC_PLLCFGR1_CKREFST  BIT(28)

/* RCC: the other registers of a PLL, counted from the first one */
#define RCC_PLLCFGR2               0x04U
#define RCC_PLLCFGR2_FREFDIV       GENMASK(5, 0)
#define RCC_PLLCFGR2_FBDIV         GENMASK(27, 16)
#define RCC_PLLCFGR3               0x08U
#define RCC_PLLCFGR3_FRACIN        GENMASK(23, 0)
#define RCC_PLLCFGR3_DOWNSPREAD    BIT(24)
#define RCC_PLLCFGR3_DACEN         BIT(25)
#define RCC_PLLCFGR3_SSCGDIS       BIT(26)
#define RCC_PLLCFGR4               0x0CU
#define RCC_PLLCFGR4_DSMEN         BIT(8)
#define RCC_PLLCFGR4_FOUTPOSTDIVEN BIT(9)
#define RCC_PLLCFGR4_BYPASS        BIT(10)
#define RCC_PLLCFGR5               0x10U
#define RCC_PLLCFGR5_DIVVAL        GENMASK(3, 0)
#define RCC_PLLCFGR5_SPREAD        GENMASK(20, 16)
#define RCC_PLLCFGR6               0x18U
#define RCC_PLLCFGR6_POSTDIV1      GENMASK(2, 0)
#define RCC_PLLCFGR7               0x1CU
#define RCC_PLLCFGR7_POSTDIV2      GENMASK(2, 0)

/* RCC: channels. These registers and those of PLL4 to PLL8 take 32-bit accesses only. */
#define CKC_NUM_CHANNELS     64U
#define RCC_MUXSELCFGR       0x1000U
#define RCC_XBAR_CFGR(x)     (0x1018U + (4U * (uint32_t)(x)))
#define RCC_XBARCFGR_SEL     GENMASK(3, 0)
#define RCC_XBARCFGR_EN      BIT(6)
#define RCC_XBARCFGR_STS     BIT(7)
#define RCC_PREDIV_CFGR(x)   (0x1118U + (4U * (uint32_t)(x)))
#define RCC_PREDIVCFGR_DIV   GENMASK(9, 0)
#define RCC_PREDIV_SR(x)     (0x1218U + (4U * ((uint32_t)(x) / 32U))) /* bit x % 32: busy */
#define RCC_FINDIV_CFGR(x)   (0x1224U + (4U * (uint32_t)(x)))
#define RCC_FINDIVCFGR_DIV   GENMASK(5, 0)
#define RCC_FINDIVCFGR_EN    BIT(6)
#define RCC_FINDIV_SR(x)     (0x1324U + (4U * ((uint32_t)(x) / 32U))) /* bit x % 32: busy */

/* SSC: CPU1 clock. REQ 1 takes the clock of the RCC, 0 takes PLL1. */
#define SSC_CHGCLKREQ             0x0000U
#define SSC_CHGCLKREQ_REQ         BIT(0)
#define SSC_CHGCLKREQ_ACK         BIT(1)
#define SSC_CHGCLKREQ_DIVSEL      BIT(16) /* 0: half of the clock of the RCC */
#define SSC_CHGCLKREQ_DIVSELACK   BIT(17)

/* SSC: PLL1 */
#define SSC_PLL_FREQ1             0x0080U
#define SSC_PLL_FREQ1_FBDIV       GENMASK(11, 0)
#define SSC_PLL_FREQ1_FREFDIV     GENMASK(21, 16)
#define SSC_PLL_FREQ2             0x0090U
#define SSC_PLL_FREQ2_POSTDIV1    GENMASK(2, 0)
#define SSC_PLL_FREQ2_POSTDIV2    GENMASK(5, 3)
#define SSC_PLL_EN                0x00A0U
#define SSC_PLL_EN_PLL_EN         BIT(0)
#define SSC_PLL_EN_LOCKP          BIT(1)
#define SSC_PLL_EN_NRESET_SWPLL   BIT(2) /* 0 holds the PLL1 side of the switch in reset */

#endif /* CKC_TARGET_OFFSET_H */
