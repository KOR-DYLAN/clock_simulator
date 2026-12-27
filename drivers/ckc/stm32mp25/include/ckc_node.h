/* SPDX-License-Identifier: BSD-3-Clause */
/* STM32MP23/25 clock nodes. */

#ifndef CKC_NODE_H
#define CKC_NODE_H

/* Rate of the HSE crystal until ckc_set_rate() on CKC_HSE tells another one, 16 to 48 MHz */
#ifndef CKC_HSE_RATE
#define CKC_HSE_RATE 40000000
#endif

/*
 * Highest rate of CPU1. The reference manual has none; AN5718 tells 1200 MHz, and 1500 MHz for the
 * parts that allow it, with VDDCPU in overdrive mode.
 */
#ifndef CKC_CPU1_MAX_RATE
#define CKC_CPU1_MAX_RATE 1200000000
#endif

/*
 * What the driver leaves to the caller:
 *
 *   - Write access. The RCC takes a write only from a CPU that owns the register (RIF). RCC_BDCR
 *     also needs DBD3P = 1 in PWR_BDCR1; it holds the LSI, the LSE, the rate of the MSI and the RTC
 *     source. The driver reads this register back, and gives -EIO when a write had no effect.
 *   - A common lock. The clock and the reset of a peripheral are in one register, so give the same
 *     lock to ckc_set_lock_ops() and rst_set_lock_ops(). Between CPU1 and CPU2 it has to be a
 *     hardware semaphore, if both change the same registers.
 *   - ckc_set_rate(), ckc_pll_set_config(), ckc_pll_set_sscg() and ckc_set_enable(false) on a PLL
 *     stop its output. Move the clocks that must keep running to another source first, CPU1
 *     included. Only a new fraction of a running PLL in fractional mode needs no stop.
 *   - ckc_set_parent() on CKC_PLLx_REF: the PLL has to be off.
 *   - ckc_set_enable(false) on an oscillator that is still in use.
 *
 * The channels, CKC_CPU1 and the bus dividers change without a glitch. A change of CKC_ICN_HS_MCU
 * raises the divider of CKC_ICN_LS_MCU when that clock would become too fast, and never lowers it.
 * CKC_ICN_HS_MCU drives the RCC itself and cannot be switched off.
 *
 * CKC_RTC_SEL takes a source once; another one needs a reset of the backup domain. Set the rate of
 * CKC_HSE_RTC before selecting it. The clock of CKC_KER_USBTC has to be slower than CKC_ICN_APB4.
 *
 * A clock whose source is off has the rate 0, and no node can select a source that is off.
 *
 * ckc_set_rate() takes the highest rate that is not above the requested one. The MSI has 4 and
 * 16 MHz. ckc_div_set_value() takes the divisor minus 1.
 */

enum ckc_node_id {
    CKC_INVALID_NODE_ID = -1,

    /* Oscillators and clock inputs */
    CKC_HSI,
    CKC_HSE,
    CKC_MSI,
    CKC_LSI,
    CKC_LSE,
    CKC_HSI_KER, /* the same clocks for peripherals, which can keep them on in Stop mode */
    CKC_HSE_KER,
    CKC_MSI_KER,
    CKC_SPDIFRX_SYMB,
    CKC_AUDIOCLK, /* pin */

    /* Reference clocks of the PLLs */
    CKC_PLL1_REF,
    CKC_PLL2_REF,
    CKC_PLL3_REF,
    CKC_PLL4_REF,
    CKC_PLL5_REF,
    CKC_PLL6_REF,
    CKC_PLL7_REF,
    CKC_PLL8_REF,

    /* PLLs */
    CKC_PLL1, /* CPU1 */
    CKC_PLL2, /* DDR */
    CKC_PLL3, /* GPU */
    CKC_PLL4, /* this one and the next ones: channels */
    CKC_PLL5,
    CKC_PLL6,
    CKC_PLL7,
    CKC_PLL8,

    /* Channels 0 to 63, in this order. Each has the name of the clocks it makes. */
    CKC_ICN_HS_MCU, /* channel 0 */
    CKC_ICN_SDMMC,
    CKC_ICN_DDR,
    CKC_ICN_DISPLAY,
    CKC_ICN_HSL,
    CKC_ICN_NIC,
    CKC_ICN_VID,
    CKC_KER_LPTIM1_LPTIM2,
    CKC_KER_USART2_UART4,
    CKC_KER_USART3_UART5,
    CKC_KER_SPI2_SPI3, /* channel 10 */
    CKC_KER_SPDIFRX,
    CKC_KER_I2C1_I2C2_I3C1_I3C2,
    CKC_KER_I2C3_I2C5_I3C3,
    CKC_KER_I2C4_I2C6,
    CKC_KER_I2C7,
    CKC_KER_SPI1,
    CKC_KER_SPI4_SPI5,
    CKC_KER_SPI6_SPI7,
    CKC_KER_USART1,
    CKC_KER_USART6, /* channel 20 */
    CKC_KER_UART7_UART8,
    CKC_KER_UART9,
    CKC_KER_SAI1_MDF1,
    CKC_KER_SAI2,
    CKC_KER_SAI3_SAI4,
    CKC_KER_FDCAN,
    CKC_KER_LTDC,
    CKC_KER_DSIPHY,
    CKC_KER_DCMIPP,
    CKC_KER_CSITXESC, /* channel 30 */
    CKC_KER_CSIPHY,
    CKC_KER_LVDSPHY,
    CKC_KER_STGEN,
    CKC_KER_USB3PCIEPHY,
    CKC_KER_USBTC,
    CKC_KER_I3C4,
    CKC_KER_SPI8,
    CKC_KER_I2C8,
    CKC_KER_LPUART1,
    CKC_KER_LPTIM3, /* channel 40 */
    CKC_KER_LPTIM4_LPTIM5,
    CKC_KER_ADF1,
    CKC_KER_TSDBG,
    CKC_KER_TPIU,
    CKC_SYS_ATB_ICN_M_ETR,
    CKC_KER_ADC12,
    CKC_KER_ADC3,
    CKC_KER_OSPI1,
    CKC_KER_OSPI2,
    CKC_KER_FMC, /* channel 50 */
    CKC_KER_SDMMC1,
    CKC_KER_SDMMC2,
    CKC_KER_SDMMC3,
    CKC_KER_ETH1_ETHSW,
    CKC_KER_ETH2,
    CKC_KER_ETH1PTP_ETH2PTP,
    CKC_KER_USB2PHY1,
    CKC_KER_USB2PHY2,
    CKC_ICN_M_GPU,
    CKC_KER_ETHSWREF, /* channel 60 */
    CKC_KER_MCO1,
    CKC_KER_MCO2,
    CKC_CPU1_EXT2F,

    /* CPU1 (Cortex-A35) */
    CKC_CPU1_EXT, /* CKC_CPU1_EXT2F or half of it */
    CKC_CPU1,

    /* Clocks divided from CKC_ICN_HS_MCU, which is the clock of CPU2 */
    CKC_ICN_LS_MCU,
    CKC_ICN_APB1,
    CKC_ICN_APB2,
    CKC_ICN_APB3,
    CKC_ICN_APB4,
    CKC_ICN_APBDBG,
    CKC_KER_TIMG1, /* timers 2 to 7 and 10 to 14 */
    CKC_KER_TIMG2, /* timers 1, 8, 15 to 17 and 20 */

    /* Source selects behind the channels */
    CKC_HSE_RTC, /* divided HSE */
    CKC_RTC_SEL,
    CKC_D3PER, /* bus of the D3 domain while CPU1 and CPU2 are stopped */
    CKC_CPU3_SYSTICK,
    CKC_MCO1, /* pins */
    CKC_MCO2,
    CKC_ADC12_SEL,
    CKC_ADC3_SEL,
    CKC_DTS_SEL,
    CKC_USB2PHY1_SEL,
    CKC_USB2PHY2_SEL,
    CKC_USB3PCIEPHY_SEL,
    CKC_DSIPHY_SEL,
    CKC_DSI_BYTE_SEL, /* the DSI PHY clock is not known here and has no node */
    CKC_LVDSPHY_SEL,

    /*
     * Switches of the peripherals. The rate is that of the first working clock, or of the bus for a
     * peripheral without one. A switch turns the bus clock on and off as well.
     */
    CKC_PERIPH_DDRCP,
    CKC_PERIPH_DDRCAPB,
    CKC_PERIPH_DDRPHYCAPB,
    CKC_PERIPH_DDRPHYC,
    CKC_PERIPH_DDRCFG,
    CKC_PERIPH_SYSRAM,
    CKC_PERIPH_VDERAM,
    CKC_PERIPH_SRAM1,
    CKC_PERIPH_SRAM2,
    CKC_PERIPH_RETRAM,
    CKC_PERIPH_BKPSRAM,
    CKC_PERIPH_LPSRAM1,
    CKC_PERIPH_LPSRAM2,
    CKC_PERIPH_LPSRAM3,
    CKC_PERIPH_OSPI1,
    CKC_PERIPH_OSPI2,
    CKC_PERIPH_FMC,
    CKC_PERIPH_DBG,
    CKC_PERIPH_TRACE,
    CKC_PERIPH_STM,
    CKC_PERIPH_ETR,
    CKC_PERIPH_GPIOA,
    CKC_PERIPH_GPIOB,
    CKC_PERIPH_GPIOC,
    CKC_PERIPH_GPIOD,
    CKC_PERIPH_GPIOE,
    CKC_PERIPH_GPIOF,
    CKC_PERIPH_GPIOG,
    CKC_PERIPH_GPIOH,
    CKC_PERIPH_GPIOI,
    CKC_PERIPH_GPIOJ,
    CKC_PERIPH_GPIOK,
    CKC_PERIPH_GPIOZ,
    CKC_PERIPH_HPDMA1,
    CKC_PERIPH_HPDMA2,
    CKC_PERIPH_HPDMA3,
    CKC_PERIPH_LPDMA,
    CKC_PERIPH_HSEM,
    CKC_PERIPH_IPCC1,
    CKC_PERIPH_IPCC2,
    CKC_PERIPH_RTC,
    CKC_PERIPH_SYSCPU1,
    CKC_PERIPH_BSEC,
    CKC_PERIPH_TIM1,
    CKC_PERIPH_TIM2,
    CKC_PERIPH_TIM3,
    CKC_PERIPH_TIM4,
    CKC_PERIPH_TIM5,
    CKC_PERIPH_TIM6,
    CKC_PERIPH_TIM7,
    CKC_PERIPH_TIM8,
    CKC_PERIPH_TIM10,
    CKC_PERIPH_TIM11,
    CKC_PERIPH_TIM12,
    CKC_PERIPH_TIM13,
    CKC_PERIPH_TIM14,
    CKC_PERIPH_TIM15,
    CKC_PERIPH_TIM16,
    CKC_PERIPH_TIM17,
    CKC_PERIPH_TIM20,
    CKC_PERIPH_LPTIM1,
    CKC_PERIPH_LPTIM2,
    CKC_PERIPH_LPTIM3,
    CKC_PERIPH_LPTIM4,
    CKC_PERIPH_LPTIM5,
    CKC_PERIPH_SPI1,
    CKC_PERIPH_SPI2,
    CKC_PERIPH_SPI3,
    CKC_PERIPH_SPI4,
    CKC_PERIPH_SPI5,
    CKC_PERIPH_SPI6,
    CKC_PERIPH_SPI7,
    CKC_PERIPH_SPI8,
    CKC_PERIPH_SPDIFRX,
    CKC_PERIPH_USART1,
    CKC_PERIPH_USART2,
    CKC_PERIPH_USART3,
    CKC_PERIPH_UART4,
    CKC_PERIPH_UART5,
    CKC_PERIPH_USART6,
    CKC_PERIPH_UART7,
    CKC_PERIPH_UART8,
    CKC_PERIPH_UART9,
    CKC_PERIPH_LPUART1,
    CKC_PERIPH_I2C1,
    CKC_PERIPH_I2C2,
    CKC_PERIPH_I2C3,
    CKC_PERIPH_I2C4,
    CKC_PERIPH_I2C5,
    CKC_PERIPH_I2C6,
    CKC_PERIPH_I2C7,
    CKC_PERIPH_I2C8,
    CKC_PERIPH_SAI1,
    CKC_PERIPH_SAI2,
    CKC_PERIPH_SAI3,
    CKC_PERIPH_SAI4,
    CKC_PERIPH_MDF1,
    CKC_PERIPH_ADF1,
    CKC_PERIPH_FDCAN,
    CKC_PERIPH_HDP,
    CKC_PERIPH_ADC12,
    CKC_PERIPH_ADC3,
    CKC_PERIPH_ETH1_MAC,
    CKC_PERIPH_ETH1,
    CKC_PERIPH_ETH1_TX,
    CKC_PERIPH_ETH1_RX,
    CKC_PERIPH_ETH2_MAC,
    CKC_PERIPH_ETH2,
    CKC_PERIPH_ETH2_TX,
    CKC_PERIPH_ETH2_RX,
    CKC_PERIPH_USBH,
    CKC_PERIPH_USB2PHY1,
    CKC_PERIPH_USB2PHY2,
    CKC_PERIPH_USB3DR,
    CKC_PERIPH_USB3PCIEPHY,
    CKC_PERIPH_PCIE,
    CKC_PERIPH_UCPD,
    CKC_PERIPH_ETHSW_MAC,
    CKC_PERIPH_ETHSW,
    CKC_PERIPH_ETHSW_REF,
    CKC_PERIPH_ETHSWACM,
    CKC_PERIPH_ETHSWACMMSG,
    CKC_PERIPH_STGEN,
    CKC_PERIPH_SDMMC1,
    CKC_PERIPH_SDMMC2,
    CKC_PERIPH_SDMMC3,
    CKC_PERIPH_GPU,
    CKC_PERIPH_LTDC,
    CKC_PERIPH_DSI,
    CKC_PERIPH_LVDS,
    CKC_PERIPH_CSI,
    CKC_PERIPH_DCMIPP,
    CKC_PERIPH_CCI,
    CKC_PERIPH_VDEC,
    CKC_PERIPH_VENC,
    CKC_PERIPH_RNG,
    CKC_PERIPH_PKA,
    CKC_PERIPH_SAES,
    CKC_PERIPH_HASH,
    CKC_PERIPH_CRYP1,
    CKC_PERIPH_CRYP2,
    CKC_PERIPH_IWDG1,
    CKC_PERIPH_IWDG2,
    CKC_PERIPH_IWDG3,
    CKC_PERIPH_IWDG4,
    CKC_PERIPH_IWDG5,
    CKC_PERIPH_WWDG1,
    CKC_PERIPH_WWDG2,
    CKC_PERIPH_VREFBUF,
    CKC_PERIPH_DTS,
    CKC_PERIPH_CRC,
    CKC_PERIPH_SERC,
    CKC_PERIPH_OSPIIOM,
    CKC_PERIPH_GICV2M,
    CKC_PERIPH_I3C1,
    CKC_PERIPH_I3C2,
    CKC_PERIPH_I3C3,
    CKC_PERIPH_I3C4,

    NUM_CKC_NODE
};

#endif /* CKC_NODE_H */
