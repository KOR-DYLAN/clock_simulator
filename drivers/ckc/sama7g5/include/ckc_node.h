/* SPDX-License-Identifier: BSD-3-Clause */
/* SAMA7G5 clock nodes. */

#ifndef CKC_NODE_H
#define CKC_NODE_H

/*
 * Rate of the main crystal until ckc_set_rate() on CKC_MAIN_XTAL tells another one. The call only
 * tells the driver; the USB PHYs need PMC_XTALF as well.
 */
#ifndef CKC_MAIN_XTAL_RATE
#define CKC_MAIN_XTAL_RATE 24000000
#endif

/*
 * The driver does not check who uses a clock. Before these calls, the caller moves the clocks that
 * must keep running to another source, and stops the others:
 *
 *   - ckc_set_rate(), ckc_pll_set_config() and ckc_set_enable(false) on a PLL. A running PLL keeps
 *     its output while it moves to the new rate, but that output is not usable until it has locked
 *     again. The rate of the clocks behind the PLL changes with it and may exceed their limits.
 *   - ckc_set_parent() on CKC_MAINCK, which is the reference of five PLLs, and switching off an
 *     oscillator.
 *   - ckc_set_rate() and ckc_set_parent() on a generic clock or a clock output that is on: it stops
 *     for the change. The peripheral must not be working then.
 *
 * CKC_FCLK, CKC_MCK0, CKC_MCK1, CKC_MCK3 and CKC_MCK4 change without a stop. A change of CKC_FCLK
 * raises the divider of CKC_MCK0 when that clock would become too fast, and never lowers it.
 *
 * A clock whose source is off has the rate 0, and no node can select a source that is off. The
 * highest rate of CKC_FCLK assumes VDDCPU >= 1.22 V: 800 MHz need 1.12 V and 600 MHz 1.03 V.
 *
 * The pin of CKC_AUDIOPLL_IO is on with any divisor above 1, so ckc_set_rate() may turn it on.
 *
 * ckc_set_rate() takes the highest rate that is not above the requested one. ckc_div_set_value()
 * takes the divisor minus 1.
 */

enum ckc_node_id {
    CKC_INVALID_NODE_ID = -1,

    /* Oscillators */
    CKC_SLOW_RC, /* also MD_SLCK */
    CKC_XTAL32K,
    CKC_MAIN_RC,
    CKC_MAIN_XTAL,

    /* Oscillator selection */
    CKC_TD_SLCK, /* once on the crystal, going back needs a power cycle of VDDBU */
    CKC_MAINCK,

    /* PLLs */
    CKC_CPUPLL,
    CKC_SYSPLL,
    CKC_DDRPLL,
    CKC_IMGPLL,
    CKC_BAUDPLL,
    CKC_AUDIOPLL,
    CKC_ETHPLL,
    CKC_AUDIOPLL_IO, /* AUDIOCLK pin */

    /* CPU and bus clocks */
    CKC_FCLK, /* free-running CPU clock, the source of the next two */
    CKC_CPU_CLK,
    CKC_MCK0,
    CKC_MCK1,
    CKC_MCK2, /* hard-wired to CKC_DDRPLL */
    CKC_MCK3,
    CKC_MCK4,

    /* Clock output pins */
    CKC_PCK0,
    CKC_PCK1,
    CKC_PCK2,
    CKC_PCK3,
    CKC_PCK4,
    CKC_PCK5,
    CKC_PCK6,
    CKC_PCK7,

    /* Bus clocks of the peripherals. CKC_PERIPH_PIOA is for all PIO ports. */
    CKC_PERIPH_PIOA,
    CKC_PERIPH_SFR,
    CKC_PERIPH_HSMC,
    CKC_PERIPH_XDMAC0,
    CKC_PERIPH_XDMAC1,
    CKC_PERIPH_XDMAC2,
    CKC_PERIPH_ACC,
    CKC_PERIPH_AES,
    CKC_PERIPH_TZAESBASC,
    CKC_PERIPH_ASRC,
    CKC_PERIPH_CPKCC,
    CKC_PERIPH_CSI,
    CKC_PERIPH_CSI2DC,
    CKC_PERIPH_EIC,
    CKC_PERIPH_FLEXCOM0,
    CKC_PERIPH_FLEXCOM1,
    CKC_PERIPH_FLEXCOM2,
    CKC_PERIPH_FLEXCOM3,
    CKC_PERIPH_FLEXCOM4,
    CKC_PERIPH_FLEXCOM5,
    CKC_PERIPH_FLEXCOM6,
    CKC_PERIPH_FLEXCOM7,
    CKC_PERIPH_FLEXCOM8,
    CKC_PERIPH_FLEXCOM9,
    CKC_PERIPH_FLEXCOM10,
    CKC_PERIPH_FLEXCOM11,
    CKC_PERIPH_GMAC0,
    CKC_PERIPH_GMAC1,
    CKC_PERIPH_ICM,
    CKC_PERIPH_ISC,
    CKC_PERIPH_I2SMCC0,
    CKC_PERIPH_I2SMCC1,
    CKC_PERIPH_MCAN0,
    CKC_PERIPH_MCAN1,
    CKC_PERIPH_MCAN2,
    CKC_PERIPH_MCAN3,
    CKC_PERIPH_MCAN4,
    CKC_PERIPH_MCAN5,
    CKC_PERIPH_PDMC0,
    CKC_PERIPH_PDMC1,
    CKC_PERIPH_PIT64B0,
    CKC_PERIPH_PIT64B1,
    CKC_PERIPH_PIT64B2,
    CKC_PERIPH_PIT64B3,
    CKC_PERIPH_PIT64B4,
    CKC_PERIPH_PIT64B5,
    CKC_PERIPH_PWM,
    CKC_PERIPH_QSPI0,
    CKC_PERIPH_QSPI1,
    CKC_PERIPH_SDMMC0,
    CKC_PERIPH_SDMMC1,
    CKC_PERIPH_SDMMC2,
    CKC_PERIPH_SHA,
    CKC_PERIPH_SPDIFRX,
    CKC_PERIPH_SPDIFTX,
    CKC_PERIPH_SSC0,
    CKC_PERIPH_SSC1,
    CKC_PERIPH_TC0_CH0,
    CKC_PERIPH_TC0_CH1,
    CKC_PERIPH_TC0_CH2,
    CKC_PERIPH_TC1_CH0,
    CKC_PERIPH_TC1_CH1,
    CKC_PERIPH_TC1_CH2,
    CKC_PERIPH_TCPCA,
    CKC_PERIPH_TCPCB,
    CKC_PERIPH_TDES,
    CKC_PERIPH_TRNG,
    CKC_PERIPH_TZAESB,
    CKC_PERIPH_UDPHSA,
    CKC_PERIPH_UDPHSB,
    CKC_PERIPH_UHPHS,

    /* Generic clocks. The ADC has no bus clock: its registers need the generic clock. */
    CKC_GCLK_ADC,
    CKC_GCLK_ARM,
    CKC_GCLK_ASRC,
    CKC_GCLK_CSI,
    CKC_GCLK_FLEXCOM0,
    CKC_GCLK_FLEXCOM1,
    CKC_GCLK_FLEXCOM2,
    CKC_GCLK_FLEXCOM3,
    CKC_GCLK_FLEXCOM4,
    CKC_GCLK_FLEXCOM5,
    CKC_GCLK_FLEXCOM6,
    CKC_GCLK_FLEXCOM7,
    CKC_GCLK_FLEXCOM8,
    CKC_GCLK_FLEXCOM9,
    CKC_GCLK_FLEXCOM10,
    CKC_GCLK_FLEXCOM11,
    CKC_GCLK_GMAC0,
    CKC_GCLK_GMAC1,
    CKC_GCLK_GMAC0_TSU,
    CKC_GCLK_GMAC1_TSU,
    CKC_GCLK_I2SMCC0,
    CKC_GCLK_I2SMCC1,
    CKC_GCLK_MCAN0,
    CKC_GCLK_MCAN1,
    CKC_GCLK_MCAN2,
    CKC_GCLK_MCAN3,
    CKC_GCLK_MCAN4,
    CKC_GCLK_MCAN5,
    CKC_GCLK_PDMC0,
    CKC_GCLK_PDMC1,
    CKC_GCLK_PIT64B0,
    CKC_GCLK_PIT64B1,
    CKC_GCLK_PIT64B2,
    CKC_GCLK_PIT64B3,
    CKC_GCLK_PIT64B4,
    CKC_GCLK_PIT64B5,
    CKC_GCLK_QSPI0,
    CKC_GCLK_QSPI1,
    CKC_GCLK_SDMMC0,
    CKC_GCLK_SDMMC1,
    CKC_GCLK_SDMMC2,
    CKC_GCLK_SPDIFRX,
    CKC_GCLK_SPDIFTX,
    CKC_GCLK_TC0_CH0,
    CKC_GCLK_TC1_CH0,
    CKC_GCLK_TCPCA,
    CKC_GCLK_TCPCB,

    NUM_CKC_NODE
};

#endif /* CKC_NODE_H */
