// SPDX-License-Identifier: BSD-3-Clause
/* STM32MP23/25 clock tree. */

#include "ckc_clock.h"
#include "ckc_target_ctrl.h"
#include "ckc_target_offset.h"

/* Node with a source select; the meaning of the bit member is in ckc_target_types.h */
#define CKC_DECLARE_SOURCES(_id, _name, _type, _block_id, _parents, _offset, _sfr_type, _bit) \
    [_id] = { .src.parents = (_parents), \
              .offset = (_offset), \
              .type = (uint8_t)(_type), \
              .block_id = (uint8_t)(_block_id), \
              .num_parents = (uint8_t)CKC_ARRAY_LEN(_parents), \
              .sfr_type = (_sfr_type), \
              .bit = (_bit), \
              CKC_NODE_NAME(_name) }

#define CKC_DECLARE_LINK(_id, _name, _parent) \
    CKC_DECLARE_SINGLE(_id, _name, CKC_CLK_TYPE_LINK, RCC__SFR, _parent, 0, 0, 0)

#define CKC_DECLARE_RCC_MUX(_id, _name, _parents, _offset, _sfr_type, _bit) \
    CKC_DECLARE_SOURCES(_id, _name, CKC_CLK_TYPE_MUX, RCC__SFR, _parents, _offset, _sfr_type, _bit)

/* Source select without a switch: a field of one or two bits */
#define CKC_MUX1(_id, _name, _parents, _offset, _bit) \
    CKC_DECLARE_RCC_MUX(_id, _name, _parents, _offset, CKC_MUX_1BIT, _bit)
#define CKC_MUX2(_id, _name, _parents, _offset, _bit) \
    CKC_DECLARE_RCC_MUX(_id, _name, _parents, _offset, CKC_MUX_2BIT, _bit)

/* The PLLs of the RCC start with their first register. */
#define CKC_DECLARE_FRACPLL(_id, _name, _parent, _offset) \
    CKC_DECLARE_PLL(_id, _name, RCC__SFR, _parent, _offset, CKC_PLL_ID_FRACPLL)

#define CKC_CHANNEL(_id, _name, _parents, _channel) \
    CKC_DECLARE_SOURCES(_id, _name, CKC_CLK_TYPE_CHANNEL, RCC__SFR, _parents, \
                        RCC_XBAR_CFGR(_channel), 0, _channel)

#define CKC_DIV(_id, _name, _parent, _offset, _sfr_type) \
    CKC_DECLARE_DIV(_id, _name, RCC__SFR, _parent, _offset, _sfr_type)

#define CKC_GATE(_id, _name, _parent, _offset, _bit) \
    CKC_DECLARE_GATE_MASK(_id, _name, RCC__SFR, _parent, _offset, _bit, 0)

/* Set by ckc_init() and ckc_set_rate(); the inputs have no clock until then. */
static int64_t ckc_hse_rate = CKC_HSE_RATE;
static int64_t ckc_spdifrx_symb_rate;
static int64_t ckc_audioclk_rate;

/* Highest rates in MHz, by channel number */
const uint16_t ckc_channel_max_mhz[CKC_NUM_CHANNELS] = {
    400U, 200U, 600U, 400U, 300U, 400U, 600U, 100U, /*  0 */
    100U, 100U, 133U, 200U, 200U, 100U, 100U, 133U, /*  8 */
    200U, 133U, 133U, 133U, 100U, 100U, 100U, 133U, /* 16 */
    133U, 133U, 133U, 314U,  27U, 333U,  20U,  27U, /* 24 */
     27U,  64U,  25U,  64U, 133U, 133U, 133U, 133U, /* 32 */
    100U, 100U, 133U,  64U, 200U, 400U, 133U, 133U, /* 40 */
    133U, 133U, 200U, 200U, 200U, 200U, 125U, 125U, /* 48 */
    200U,  24U,  24U, 600U,  50U, 160U, 160U, 400U, /* 56 */
};

static const enum ckc_node_id ckc_pll_ref_parents[] = { CKC_HSI, CKC_HSE, CKC_MSI };

/* Channels: all of them take PLL4 to PLL8 and the HSI. */
#define CKC_CHANNEL_PLLS CKC_PLL4, CKC_PLL5, CKC_PLL6, CKC_PLL7, CKC_PLL8

static const enum ckc_node_id ckc_bus_parents[] = {
    CKC_CHANNEL_PLLS, CKC_HSI, CKC_HSE, CKC_MSI,
};

static const enum ckc_node_id ckc_low_parents[] = {
    CKC_CHANNEL_PLLS, CKC_HSI, CKC_NO_PARENT, CKC_NO_PARENT, CKC_NO_PARENT, CKC_NO_PARENT,
    CKC_NO_PARENT, CKC_NO_PARENT, CKC_NO_PARENT, CKC_LSI, CKC_LSE,
};

static const enum ckc_node_id ckc_osc_parents[] = {
    CKC_CHANNEL_PLLS, CKC_HSI, CKC_HSE, CKC_MSI, CKC_HSI_KER, CKC_HSE_KER, CKC_MSI_KER,
};

static const enum ckc_node_id ckc_audio_osc_parents[] = {
    CKC_CHANNEL_PLLS, CKC_HSI, CKC_HSE, CKC_MSI, CKC_HSI_KER, CKC_HSE_KER, CKC_MSI_KER,
    CKC_NO_PARENT, CKC_AUDIOCLK,
};

static const enum ckc_node_id ckc_hsi_parents[] = {
    CKC_CHANNEL_PLLS, CKC_HSI, CKC_NO_PARENT, CKC_NO_PARENT, CKC_HSI_KER,
};

static const enum ckc_node_id ckc_hsi_msi_parents[] = {
    CKC_CHANNEL_PLLS, CKC_HSI, CKC_NO_PARENT, CKC_MSI, CKC_HSI_KER, CKC_NO_PARENT, CKC_MSI_KER,
};

static const enum ckc_node_id ckc_audio_parents[] = {
    CKC_CHANNEL_PLLS, CKC_HSI, CKC_HSE, CKC_MSI, CKC_HSI_KER, CKC_HSE_KER, CKC_MSI_KER,
    CKC_SPDIFRX_SYMB, CKC_AUDIOCLK,
};

static const enum ckc_node_id ckc_hse_parents[] = {
    CKC_CHANNEL_PLLS, CKC_HSI, CKC_HSE, CKC_NO_PARENT, CKC_NO_PARENT, CKC_HSE_KER,
};

static const enum ckc_node_id ckc_pll_parents[] = {
    CKC_CHANNEL_PLLS, CKC_HSI,
};

static const enum ckc_node_id ckc_hsi_hse_parents[] = {
    CKC_CHANNEL_PLLS, CKC_HSI, CKC_HSE, CKC_NO_PARENT, CKC_HSI_KER, CKC_HSE_KER,
};

static const enum ckc_node_id ckc_mco_parents[] = {
    CKC_CHANNEL_PLLS, CKC_HSI, CKC_HSE, CKC_MSI, CKC_HSI_KER, CKC_HSE_KER, CKC_MSI_KER,
    CKC_SPDIFRX_SYMB, CKC_AUDIOCLK, CKC_LSI, CKC_LSE,
};

/* Source selects behind the channels. The other source of the MCO pins is a test signal. */
static const enum ckc_node_id ckc_cpu1_parents[] = { CKC_PLL1, CKC_CPU1_EXT };
static const enum ckc_node_id ckc_rtc_parents[] = { CKC_NO_PARENT, CKC_LSE, CKC_LSI, CKC_HSE_RTC };
static const enum ckc_node_id ckc_d3per_parents[] = { CKC_MSI_KER, CKC_LSI, CKC_LSE };
static const enum ckc_node_id ckc_systick_parents[] = { CKC_LSI, CKC_LSE };
static const enum ckc_node_id ckc_mco1_parents[] = { CKC_KER_MCO1, CKC_NO_PARENT };
static const enum ckc_node_id ckc_mco2_parents[] = { CKC_KER_MCO2, CKC_NO_PARENT };
static const enum ckc_node_id ckc_adc12_parents[] = { CKC_KER_ADC12, CKC_ICN_LS_MCU };
static const enum ckc_node_id ckc_adc3_parents[] = { CKC_KER_ADC3, CKC_ICN_LS_MCU, CKC_KER_ADC12 };
static const enum ckc_node_id ckc_dts_parents[] = { CKC_HSI_KER, CKC_HSE_KER, CKC_MSI_KER };
static const enum ckc_node_id ckc_usb2phy1_parents[] = { CKC_KER_USB2PHY1, CKC_HSE_KER };
static const enum ckc_node_id ckc_usb2phy2_parents[] = { CKC_KER_USB2PHY2, CKC_HSE_KER };
static const enum ckc_node_id ckc_usb3pciephy_parents[] = { CKC_KER_USB3PCIEPHY, CKC_HSE_KER };
static const enum ckc_node_id ckc_dsiphy_parents[] = { CKC_KER_DSIPHY, CKC_HSE };
static const enum ckc_node_id ckc_dsi_byte_parents[] = { CKC_NO_PARENT, CKC_KER_LTDC };
static const enum ckc_node_id ckc_lvdsphy_parents[] = { CKC_KER_LVDSPHY, CKC_HSE_KER };

const struct ckc_clock ckc_clock_table[NUM_CKC_NODE] = {
    CKC_DECLARE_FIXED(   CKC_HSI,                     "hsi",                     64000000),
    CKC_DECLARE_FIXED(   CKC_LSI,                     "lsi",                     32000),
    CKC_DECLARE_FIXED(   CKC_LSE,                     "lse",                     32768),
    [CKC_MSI] = { .type = CKC_CLK_TYPE_MSI, CKC_NODE_NAME("msi") },
    CKC_DECLARE_EXTERNAL(CKC_HSE,                     "hse",                     &ckc_hse_rate),
    CKC_DECLARE_EXTERNAL(CKC_SPDIFRX_SYMB,            "spdifrx_symb",            &ckc_spdifrx_symb_rate),
    CKC_DECLARE_EXTERNAL(CKC_AUDIOCLK,                "audioclk",                &ckc_audioclk_rate),
    CKC_DECLARE_LINK(    CKC_HSI_KER,                 "hsi_ker",                 CKC_HSI),
    CKC_DECLARE_LINK(    CKC_HSE_KER,                 "hse_ker",                 CKC_HSE),
    CKC_DECLARE_LINK(    CKC_MSI_KER,                 "msi_ker",                 CKC_MSI),

    CKC_MUX2(            CKC_PLL1_REF,                "pll1_ref",                ckc_pll_ref_parents,     RCC_MUXSELCFGR, 20),
    CKC_MUX2(            CKC_PLL2_REF,                "pll2_ref",                ckc_pll_ref_parents,     RCC_MUXSELCFGR, 24),
    CKC_MUX2(            CKC_PLL3_REF,                "pll3_ref",                ckc_pll_ref_parents,     RCC_MUXSELCFGR, 28),
    CKC_MUX2(            CKC_PLL4_REF,                "pll4_ref",                ckc_pll_ref_parents,     RCC_MUXSELCFGR, 0),
    CKC_MUX2(            CKC_PLL5_REF,                "pll5_ref",                ckc_pll_ref_parents,     RCC_MUXSELCFGR, 4),
    CKC_MUX2(            CKC_PLL6_REF,                "pll6_ref",                ckc_pll_ref_parents,     RCC_MUXSELCFGR, 8),
    CKC_MUX2(            CKC_PLL7_REF,                "pll7_ref",                ckc_pll_ref_parents,     RCC_MUXSELCFGR, 12),
    CKC_MUX2(            CKC_PLL8_REF,                "pll8_ref",                ckc_pll_ref_parents,     RCC_MUXSELCFGR, 16),

    CKC_DECLARE_PLL(     CKC_PLL1,                    "pll1",                    SSC__SFR, CKC_PLL1_REF,   SSC_PLL_FREQ1, CKC_PLL_ID_CPUPLL),
    CKC_DECLARE_FRACPLL( CKC_PLL2,                    "pll2",                    CKC_PLL2_REF, RCC_PLL_CFGR1(2)),
    CKC_DECLARE_FRACPLL( CKC_PLL3,                    "pll3",                    CKC_PLL3_REF, RCC_PLL_CFGR1(3)),
    CKC_DECLARE_FRACPLL( CKC_PLL4,                    "pll4",                    CKC_PLL4_REF, RCC_PLL_CFGR1(4)),
    CKC_DECLARE_FRACPLL( CKC_PLL5,                    "pll5",                    CKC_PLL5_REF, RCC_PLL_CFGR1(5)),
    CKC_DECLARE_FRACPLL( CKC_PLL6,                    "pll6",                    CKC_PLL6_REF, RCC_PLL_CFGR1(6)),
    CKC_DECLARE_FRACPLL( CKC_PLL7,                    "pll7",                    CKC_PLL7_REF, RCC_PLL_CFGR1(7)),
    CKC_DECLARE_FRACPLL( CKC_PLL8,                    "pll8",                    CKC_PLL8_REF, RCC_PLL_CFGR1(8)),

    CKC_CHANNEL(         CKC_ICN_HS_MCU,              "icn_hs_mcu",              ckc_bus_parents,       0),
    CKC_CHANNEL(         CKC_ICN_SDMMC,               "icn_sdmmc",               ckc_bus_parents,       1),
    CKC_CHANNEL(         CKC_ICN_DDR,                 "icn_ddr",                 ckc_bus_parents,       2),
    CKC_CHANNEL(         CKC_ICN_DISPLAY,             "icn_display",             ckc_bus_parents,       3),
    CKC_CHANNEL(         CKC_ICN_HSL,                 "icn_hsl",                 ckc_bus_parents,       4),
    CKC_CHANNEL(         CKC_ICN_NIC,                 "icn_nic",                 ckc_bus_parents,       5),
    CKC_CHANNEL(         CKC_ICN_VID,                 "icn_vid",                 ckc_bus_parents,       6),
    CKC_CHANNEL(         CKC_KER_LPTIM1_LPTIM2,       "ker_lptim1_lptim2",       ckc_low_parents,       7),
    CKC_CHANNEL(         CKC_KER_USART2_UART4,        "ker_usart2_uart4",        ckc_osc_parents,       8),
    CKC_CHANNEL(         CKC_KER_USART3_UART5,        "ker_usart3_uart5",        ckc_osc_parents,       9),
    CKC_CHANNEL(         CKC_KER_SPI2_SPI3,           "ker_spi2_spi3",           ckc_audio_osc_parents, 10),
    CKC_CHANNEL(         CKC_KER_SPDIFRX,             "ker_spdifrx",             ckc_hsi_parents,       11),
    CKC_CHANNEL(         CKC_KER_I2C1_I2C2_I3C1_I3C2, "ker_i2c1_i2c2_i3c1_i3c2", ckc_hsi_msi_parents,   12),
    CKC_CHANNEL(         CKC_KER_I2C3_I2C5_I3C3,      "ker_i2c3_i2c5_i3c3",      ckc_hsi_msi_parents,   13),
    CKC_CHANNEL(         CKC_KER_I2C4_I2C6,           "ker_i2c4_i2c6",           ckc_hsi_msi_parents,   14),
    CKC_CHANNEL(         CKC_KER_I2C7,                "ker_i2c7",                ckc_hsi_msi_parents,   15),
    CKC_CHANNEL(         CKC_KER_SPI1,                "ker_spi1",                ckc_audio_osc_parents, 16),
    CKC_CHANNEL(         CKC_KER_SPI4_SPI5,           "ker_spi4_spi5",           ckc_audio_osc_parents, 17),
    CKC_CHANNEL(         CKC_KER_SPI6_SPI7,           "ker_spi6_spi7",           ckc_audio_osc_parents, 18),
    CKC_CHANNEL(         CKC_KER_USART1,              "ker_usart1",              ckc_osc_parents,       19),
    CKC_CHANNEL(         CKC_KER_USART6,              "ker_usart6",              ckc_osc_parents,       20),
    CKC_CHANNEL(         CKC_KER_UART7_UART8,         "ker_uart7_uart8",         ckc_osc_parents,       21),
    CKC_CHANNEL(         CKC_KER_UART9,               "ker_uart9",               ckc_osc_parents,       22),
    CKC_CHANNEL(         CKC_KER_SAI1_MDF1,           "ker_sai1_mdf1",           ckc_audio_parents,     23),
    CKC_CHANNEL(         CKC_KER_SAI2,                "ker_sai2",                ckc_audio_parents,     24),
    CKC_CHANNEL(         CKC_KER_SAI3_SAI4,           "ker_sai3_sai4",           ckc_audio_parents,     25),
    CKC_CHANNEL(         CKC_KER_FDCAN,               "ker_fdcan",               ckc_hse_parents,       26),
    CKC_CHANNEL(         CKC_KER_LTDC,                "ker_ltdc",                ckc_pll_parents,       27),
    CKC_CHANNEL(         CKC_KER_DSIPHY,              "ker_dsiphy",              ckc_hse_parents,       28),
    CKC_CHANNEL(         CKC_KER_DCMIPP,              "ker_dcmipp",              ckc_pll_parents,       29),
    CKC_CHANNEL(         CKC_KER_CSITXESC,            "ker_csitxesc",            ckc_hse_parents,       30),
    CKC_CHANNEL(         CKC_KER_CSIPHY,              "ker_csiphy",              ckc_hse_parents,       31),
    CKC_CHANNEL(         CKC_KER_LVDSPHY,             "ker_lvdsphy",             ckc_hse_parents,       32),
    CKC_CHANNEL(         CKC_KER_STGEN,               "ker_stgen",               ckc_hsi_hse_parents,   33),
    CKC_CHANNEL(         CKC_KER_USB3PCIEPHY,         "ker_usb3pciephy",         ckc_hse_parents,       34),
    CKC_CHANNEL(         CKC_KER_USBTC,               "ker_usbtc",               ckc_hsi_hse_parents,   35),
    CKC_CHANNEL(         CKC_KER_I3C4,                "ker_i3c4",                ckc_hsi_msi_parents,   36),
    CKC_CHANNEL(         CKC_KER_SPI8,                "ker_spi8",                ckc_audio_osc_parents, 37),
    CKC_CHANNEL(         CKC_KER_I2C8,                "ker_i2c8",                ckc_hsi_msi_parents,   38),
    CKC_CHANNEL(         CKC_KER_LPUART1,             "ker_lpuart1",             ckc_osc_parents,       39),
    CKC_CHANNEL(         CKC_KER_LPTIM3,              "ker_lptim3",              ckc_low_parents,       40),
    CKC_CHANNEL(         CKC_KER_LPTIM4_LPTIM5,       "ker_lptim4_lptim5",       ckc_low_parents,       41),
    CKC_CHANNEL(         CKC_KER_ADF1,                "ker_adf1",                ckc_osc_parents,       42),
    CKC_CHANNEL(         CKC_KER_TSDBG,               "ker_tsdbg",               ckc_pll_parents,       43),
    CKC_CHANNEL(         CKC_KER_TPIU,                "ker_tpiu",                ckc_pll_parents,       44),
    CKC_CHANNEL(         CKC_SYS_ATB_ICN_M_ETR,       "sys_atb_icn_m_etr",       ckc_pll_parents,       45),
    CKC_CHANNEL(         CKC_KER_ADC12,               "ker_adc12",               ckc_osc_parents,       46),
    CKC_CHANNEL(         CKC_KER_ADC3,                "ker_adc3",                ckc_pll_parents,       47),
    CKC_CHANNEL(         CKC_KER_OSPI1,               "ker_ospi1",               ckc_pll_parents,       48),
    CKC_CHANNEL(         CKC_KER_OSPI2,               "ker_ospi2",               ckc_pll_parents,       49),
    CKC_CHANNEL(         CKC_KER_FMC,                 "ker_fmc",                 ckc_pll_parents,       50),
    CKC_CHANNEL(         CKC_KER_SDMMC1,              "ker_sdmmc1",              ckc_hsi_parents,       51),
    CKC_CHANNEL(         CKC_KER_SDMMC2,              "ker_sdmmc2",              ckc_hsi_parents,       52),
    CKC_CHANNEL(         CKC_KER_SDMMC3,              "ker_sdmmc3",              ckc_hsi_parents,       53),
    CKC_CHANNEL(         CKC_KER_ETH1_ETHSW,          "ker_eth1_ethsw",          ckc_pll_parents,       54),
    CKC_CHANNEL(         CKC_KER_ETH2,                "ker_eth2",                ckc_pll_parents,       55),
    CKC_CHANNEL(         CKC_KER_ETH1PTP_ETH2PTP,     "ker_eth1ptp_eth2ptp",     ckc_osc_parents,       56),
    CKC_CHANNEL(         CKC_KER_USB2PHY1,            "ker_usb2phy1",            ckc_hse_parents,       57),
    CKC_CHANNEL(         CKC_KER_USB2PHY2,            "ker_usb2phy2",            ckc_hse_parents,       58),
    CKC_CHANNEL(         CKC_ICN_M_GPU,               "icn_m_gpu",               ckc_pll_parents,       59),
    CKC_CHANNEL(         CKC_KER_ETHSWREF,            "ker_ethswref",            ckc_pll_parents,       60),
    CKC_CHANNEL(         CKC_KER_MCO1,                "ker_mco1",                ckc_mco_parents,       61),
    CKC_CHANNEL(         CKC_KER_MCO2,                "ker_mco2",                ckc_mco_parents,       62),
    CKC_CHANNEL(         CKC_CPU1_EXT2F,              "cpu1_ext2f",              ckc_osc_parents,       63),

    CKC_DECLARE_DIV(     CKC_CPU1_EXT,                "cpu1_ext",                SSC__SFR, CKC_CPU1_EXT2F, SSC_CHGCLKREQ, CKC_DIV_CPU1),
    CKC_DECLARE_SOURCES( CKC_CPU1,                    "cpu1",                    CKC_CLK_TYPE_MUX, SSC__SFR, ckc_cpu1_parents, SSC_CHGCLKREQ, CKC_MUX_CPU1, 0),

    CKC_DIV(             CKC_ICN_LS_MCU,              "icn_ls_mcu",              CKC_ICN_HS_MCU, RCC_LSMCUDIVR,  CKC_DIV_LSMCU),
    CKC_DIV(             CKC_ICN_APB1,                "icn_apb1",                CKC_ICN_LS_MCU, RCC_APB1DIVR,   CKC_DIV_APB),
    CKC_DIV(             CKC_ICN_APB2,                "icn_apb2",                CKC_ICN_LS_MCU, RCC_APB2DIVR,   CKC_DIV_APB),
    CKC_DIV(             CKC_ICN_APB3,                "icn_apb3",                CKC_ICN_LS_MCU, RCC_APB3DIVR,   CKC_DIV_APB),
    CKC_DIV(             CKC_ICN_APB4,                "icn_apb4",                CKC_ICN_LS_MCU, RCC_APB4DIVR,   CKC_DIV_APB),
    CKC_DIV(             CKC_ICN_APBDBG,              "icn_apbdbg",              CKC_ICN_LS_MCU, RCC_APBDBGDIVR, CKC_DIV_APB),
    CKC_DIV(             CKC_KER_TIMG1,               "ker_timg1",               CKC_ICN_LS_MCU, RCC_TIMG1PRER,  CKC_DIV_TIMG),
    CKC_DIV(             CKC_KER_TIMG2,               "ker_timg2",               CKC_ICN_LS_MCU, RCC_TIMG2PRER,  CKC_DIV_TIMG),
    CKC_DIV(             CKC_HSE_RTC,                 "hse_rtc",                 CKC_HSE,        RCC_RTCDIVR,    CKC_DIV_RTC),

    CKC_DECLARE_RCC_MUX( CKC_RTC_SEL,                 "rtc_sel",                 ckc_rtc_parents,         RCC_BDCR,       CKC_MUX_RTC, 16),
    CKC_DECLARE_RCC_MUX( CKC_MCO1,                    "mco1",                    ckc_mco1_parents,        RCC_MCO1CFGR,   CKC_MUX_MCO, 0),
    CKC_DECLARE_RCC_MUX( CKC_MCO2,                    "mco2",                    ckc_mco2_parents,        RCC_MCO2CFGR,   CKC_MUX_MCO, 0),
    CKC_MUX2(            CKC_D3PER,                   "d3per",                   ckc_d3per_parents,       RCC_D3DCR,      16),
    CKC_MUX1(            CKC_CPU3_SYSTICK,            "cpu3_systick",            ckc_systick_parents,     RCC_BDCR,       25),
    CKC_MUX1(            CKC_ADC12_SEL,               "adc12_sel",               ckc_adc12_parents,       0x7E8,          12),
    CKC_MUX2(            CKC_ADC3_SEL,                "adc3_sel",                ckc_adc3_parents,        0x7EC,          12),
    CKC_MUX2(            CKC_DTS_SEL,                 "dts_sel",                 ckc_dts_parents,         0x8AC,          12),
    CKC_MUX1(            CKC_USB2PHY1_SEL,            "usb2phy1_sel",            ckc_usb2phy1_parents,    0x800,          15),
    CKC_MUX1(            CKC_USB2PHY2_SEL,            "usb2phy2_sel",            ckc_usb2phy2_parents,    0x804,          15),
    CKC_MUX1(            CKC_USB3PCIEPHY_SEL,         "usb3pciephy_sel",         ckc_usb3pciephy_parents, 0x80C,          15),
    CKC_MUX1(            CKC_DSIPHY_SEL,              "dsiphy_sel",              ckc_dsiphy_parents,      0x844,          15),
    CKC_MUX1(            CKC_DSI_BYTE_SEL,            "dsi_byte_sel",            ckc_dsi_byte_parents,    0x844,          12),
    CKC_MUX1(            CKC_LVDSPHY_SEL,             "lvdsphy_sel",             ckc_lvdsphy_parents,     0x850,          15),

    CKC_GATE(            CKC_PERIPH_DDRCP,            "periph_ddrcp",            CKC_ICN_DDR,                 0x4D4, 1),
    CKC_GATE(            CKC_PERIPH_DDRCAPB,          "periph_ddrcapb",          CKC_ICN_APB4,                0x4D8, 1),
    CKC_GATE(            CKC_PERIPH_DDRPHYCAPB,       "periph_ddrphycapb",       CKC_ICN_LS_MCU,              0x4DC, 1),
    CKC_GATE(            CKC_PERIPH_DDRPHYC,          "periph_ddrphyc",          CKC_PLL2,                    0x4E0, 1),
    CKC_GATE(            CKC_PERIPH_DDRCFG,           "periph_ddrcfg",           CKC_ICN_APB4,                0x4E4, 1),
    CKC_GATE(            CKC_PERIPH_SYSRAM,           "periph_sysram",           CKC_ICN_HS_MCU,              0x4F0, 1),
    CKC_GATE(            CKC_PERIPH_VDERAM,           "periph_vderam",           CKC_ICN_HS_MCU,              0x4F4, 1),
    CKC_GATE(            CKC_PERIPH_SRAM1,            "periph_sram1",            CKC_ICN_HS_MCU,              0x4F8, 1),
    CKC_GATE(            CKC_PERIPH_SRAM2,            "periph_sram2",            CKC_ICN_HS_MCU,              0x4FC, 1),
    CKC_GATE(            CKC_PERIPH_RETRAM,           "periph_retram",           CKC_ICN_HS_MCU,              0x500, 1),
    CKC_GATE(            CKC_PERIPH_BKPSRAM,          "periph_bkpsram",          CKC_ICN_LS_MCU,              0x504, 1),
    CKC_GATE(            CKC_PERIPH_LPSRAM1,          "periph_lpsram1",          CKC_ICN_LS_MCU,              0x508, 1),
    CKC_GATE(            CKC_PERIPH_LPSRAM2,          "periph_lpsram2",          CKC_ICN_LS_MCU,              0x50C, 1),
    CKC_GATE(            CKC_PERIPH_LPSRAM3,          "periph_lpsram3",          CKC_ICN_LS_MCU,              0x510, 1),
    CKC_GATE(            CKC_PERIPH_OSPI1,            "periph_ospi1",            CKC_KER_OSPI1,               0x514, 1),
    CKC_GATE(            CKC_PERIPH_OSPI2,            "periph_ospi2",            CKC_KER_OSPI2,               0x518, 1),
    CKC_GATE(            CKC_PERIPH_FMC,              "periph_fmc",              CKC_KER_FMC,                 0x51C, 1),
    CKC_GATE(            CKC_PERIPH_DBG,              "periph_dbg",              CKC_ICN_APBDBG,              0x520, 8),
    CKC_GATE(            CKC_PERIPH_TRACE,            "periph_trace",            CKC_KER_TPIU,                0x520, 9),
    CKC_GATE(            CKC_PERIPH_STM,              "periph_stm",              CKC_ICN_HS_MCU,              0x524, 1),
    CKC_GATE(            CKC_PERIPH_ETR,              "periph_etr",              CKC_SYS_ATB_ICN_M_ETR,       0x528, 1),
    CKC_GATE(            CKC_PERIPH_GPIOA,            "periph_gpioa",            CKC_ICN_LS_MCU,              0x52C, 1),
    CKC_GATE(            CKC_PERIPH_GPIOB,            "periph_gpiob",            CKC_ICN_LS_MCU,              0x530, 1),
    CKC_GATE(            CKC_PERIPH_GPIOC,            "periph_gpioc",            CKC_ICN_LS_MCU,              0x534, 1),
    CKC_GATE(            CKC_PERIPH_GPIOD,            "periph_gpiod",            CKC_ICN_LS_MCU,              0x538, 1),
    CKC_GATE(            CKC_PERIPH_GPIOE,            "periph_gpioe",            CKC_ICN_LS_MCU,              0x53C, 1),
    CKC_GATE(            CKC_PERIPH_GPIOF,            "periph_gpiof",            CKC_ICN_LS_MCU,              0x540, 1),
    CKC_GATE(            CKC_PERIPH_GPIOG,            "periph_gpiog",            CKC_ICN_LS_MCU,              0x544, 1),
    CKC_GATE(            CKC_PERIPH_GPIOH,            "periph_gpioh",            CKC_ICN_LS_MCU,              0x548, 1),
    CKC_GATE(            CKC_PERIPH_GPIOI,            "periph_gpioi",            CKC_ICN_LS_MCU,              0x54C, 1),
    CKC_GATE(            CKC_PERIPH_GPIOJ,            "periph_gpioj",            CKC_ICN_LS_MCU,              0x550, 1),
    CKC_GATE(            CKC_PERIPH_GPIOK,            "periph_gpiok",            CKC_ICN_LS_MCU,              0x554, 1),
    CKC_GATE(            CKC_PERIPH_GPIOZ,            "periph_gpioz",            CKC_ICN_LS_MCU,              0x558, 1),
    CKC_GATE(            CKC_PERIPH_HPDMA1,           "periph_hpdma1",           CKC_ICN_LS_MCU,              0x55C, 1),
    CKC_GATE(            CKC_PERIPH_HPDMA2,           "periph_hpdma2",           CKC_ICN_LS_MCU,              0x560, 1),
    CKC_GATE(            CKC_PERIPH_HPDMA3,           "periph_hpdma3",           CKC_ICN_LS_MCU,              0x564, 1),
    CKC_GATE(            CKC_PERIPH_LPDMA,            "periph_lpdma",            CKC_ICN_LS_MCU,              0x568, 1),
    CKC_GATE(            CKC_PERIPH_HSEM,             "periph_hsem",             CKC_ICN_LS_MCU,              0x56C, 1),
    CKC_GATE(            CKC_PERIPH_IPCC1,            "periph_ipcc1",            CKC_ICN_LS_MCU,              0x570, 1),
    CKC_GATE(            CKC_PERIPH_IPCC2,            "periph_ipcc2",            CKC_ICN_LS_MCU,              0x574, 1),
    CKC_GATE(            CKC_PERIPH_RTC,              "periph_rtc",              CKC_RTC_SEL,                 0x578, 1),
    CKC_GATE(            CKC_PERIPH_SYSCPU1,          "periph_syscpu1",          CKC_ICN_LS_MCU,              0x580, 1),
    CKC_GATE(            CKC_PERIPH_BSEC,             "periph_bsec",             CKC_ICN_APB3,                0x584, 1),
    CKC_GATE(            CKC_PERIPH_TIM1,             "periph_tim1",             CKC_KER_TIMG2,               0x700, 1),
    CKC_GATE(            CKC_PERIPH_TIM2,             "periph_tim2",             CKC_KER_TIMG1,               0x704, 1),
    CKC_GATE(            CKC_PERIPH_TIM3,             "periph_tim3",             CKC_KER_TIMG1,               0x708, 1),
    CKC_GATE(            CKC_PERIPH_TIM4,             "periph_tim4",             CKC_KER_TIMG1,               0x70C, 1),
    CKC_GATE(            CKC_PERIPH_TIM5,             "periph_tim5",             CKC_KER_TIMG1,               0x710, 1),
    CKC_GATE(            CKC_PERIPH_TIM6,             "periph_tim6",             CKC_KER_TIMG1,               0x714, 1),
    CKC_GATE(            CKC_PERIPH_TIM7,             "periph_tim7",             CKC_KER_TIMG1,               0x718, 1),
    CKC_GATE(            CKC_PERIPH_TIM8,             "periph_tim8",             CKC_KER_TIMG2,               0x71C, 1),
    CKC_GATE(            CKC_PERIPH_TIM10,            "periph_tim10",            CKC_KER_TIMG1,               0x720, 1),
    CKC_GATE(            CKC_PERIPH_TIM11,            "periph_tim11",            CKC_KER_TIMG1,               0x724, 1),
    CKC_GATE(            CKC_PERIPH_TIM12,            "periph_tim12",            CKC_KER_TIMG1,               0x728, 1),
    CKC_GATE(            CKC_PERIPH_TIM13,            "periph_tim13",            CKC_KER_TIMG1,               0x72C, 1),
    CKC_GATE(            CKC_PERIPH_TIM14,            "periph_tim14",            CKC_KER_TIMG1,               0x730, 1),
    CKC_GATE(            CKC_PERIPH_TIM15,            "periph_tim15",            CKC_KER_TIMG2,               0x734, 1),
    CKC_GATE(            CKC_PERIPH_TIM16,            "periph_tim16",            CKC_KER_TIMG2,               0x738, 1),
    CKC_GATE(            CKC_PERIPH_TIM17,            "periph_tim17",            CKC_KER_TIMG2,               0x73C, 1),
    CKC_GATE(            CKC_PERIPH_TIM20,            "periph_tim20",            CKC_KER_TIMG2,               0x740, 1),
    CKC_GATE(            CKC_PERIPH_LPTIM1,           "periph_lptim1",           CKC_KER_LPTIM1_LPTIM2,       0x744, 1),
    CKC_GATE(            CKC_PERIPH_LPTIM2,           "periph_lptim2",           CKC_KER_LPTIM1_LPTIM2,       0x748, 1),
    CKC_GATE(            CKC_PERIPH_LPTIM3,           "periph_lptim3",           CKC_KER_LPTIM3,              0x74C, 1),
    CKC_GATE(            CKC_PERIPH_LPTIM4,           "periph_lptim4",           CKC_KER_LPTIM4_LPTIM5,       0x750, 1),
    CKC_GATE(            CKC_PERIPH_LPTIM5,           "periph_lptim5",           CKC_KER_LPTIM4_LPTIM5,       0x754, 1),
    CKC_GATE(            CKC_PERIPH_SPI1,             "periph_spi1",             CKC_KER_SPI1,                0x758, 1),
    CKC_GATE(            CKC_PERIPH_SPI2,             "periph_spi2",             CKC_KER_SPI2_SPI3,           0x75C, 1),
    CKC_GATE(            CKC_PERIPH_SPI3,             "periph_spi3",             CKC_KER_SPI2_SPI3,           0x760, 1),
    CKC_GATE(            CKC_PERIPH_SPI4,             "periph_spi4",             CKC_KER_SPI4_SPI5,           0x764, 1),
    CKC_GATE(            CKC_PERIPH_SPI5,             "periph_spi5",             CKC_KER_SPI4_SPI5,           0x768, 1),
    CKC_GATE(            CKC_PERIPH_SPI6,             "periph_spi6",             CKC_KER_SPI6_SPI7,           0x76C, 1),
    CKC_GATE(            CKC_PERIPH_SPI7,             "periph_spi7",             CKC_KER_SPI6_SPI7,           0x770, 1),
    CKC_GATE(            CKC_PERIPH_SPI8,             "periph_spi8",             CKC_KER_SPI8,                0x774, 1),
    CKC_GATE(            CKC_PERIPH_SPDIFRX,          "periph_spdifrx",          CKC_KER_SPDIFRX,             0x778, 1),
    CKC_GATE(            CKC_PERIPH_USART1,           "periph_usart1",           CKC_KER_USART1,              0x77C, 1),
    CKC_GATE(            CKC_PERIPH_USART2,           "periph_usart2",           CKC_KER_USART2_UART4,        0x780, 1),
    CKC_GATE(            CKC_PERIPH_USART3,           "periph_usart3",           CKC_KER_USART3_UART5,        0x784, 1),
    CKC_GATE(            CKC_PERIPH_UART4,            "periph_uart4",            CKC_KER_USART2_UART4,        0x788, 1),
    CKC_GATE(            CKC_PERIPH_UART5,            "periph_uart5",            CKC_KER_USART3_UART5,        0x78C, 1),
    CKC_GATE(            CKC_PERIPH_USART6,           "periph_usart6",           CKC_KER_USART6,              0x790, 1),
    CKC_GATE(            CKC_PERIPH_UART7,            "periph_uart7",            CKC_KER_UART7_UART8,         0x794, 1),
    CKC_GATE(            CKC_PERIPH_UART8,            "periph_uart8",            CKC_KER_UART7_UART8,         0x798, 1),
    CKC_GATE(            CKC_PERIPH_UART9,            "periph_uart9",            CKC_KER_UART9,               0x79C, 1),
    CKC_GATE(            CKC_PERIPH_LPUART1,          "periph_lpuart1",          CKC_KER_LPUART1,             0x7A0, 1),
    CKC_GATE(            CKC_PERIPH_I2C1,             "periph_i2c1",             CKC_KER_I2C1_I2C2_I3C1_I3C2, 0x7A4, 1),
    CKC_GATE(            CKC_PERIPH_I2C2,             "periph_i2c2",             CKC_KER_I2C1_I2C2_I3C1_I3C2, 0x7A8, 1),
    CKC_GATE(            CKC_PERIPH_I2C3,             "periph_i2c3",             CKC_KER_I2C3_I2C5_I3C3,      0x7AC, 1),
    CKC_GATE(            CKC_PERIPH_I2C4,             "periph_i2c4",             CKC_KER_I2C4_I2C6,           0x7B0, 1),
    CKC_GATE(            CKC_PERIPH_I2C5,             "periph_i2c5",             CKC_KER_I2C3_I2C5_I3C3,      0x7B4, 1),
    CKC_GATE(            CKC_PERIPH_I2C6,             "periph_i2c6",             CKC_KER_I2C4_I2C6,           0x7B8, 1),
    CKC_GATE(            CKC_PERIPH_I2C7,             "periph_i2c7",             CKC_KER_I2C7,                0x7BC, 1),
    CKC_GATE(            CKC_PERIPH_I2C8,             "periph_i2c8",             CKC_KER_I2C8,                0x7C0, 1),
    CKC_GATE(            CKC_PERIPH_SAI1,             "periph_sai1",             CKC_KER_SAI1_MDF1,           0x7C4, 1),
    CKC_GATE(            CKC_PERIPH_SAI2,             "periph_sai2",             CKC_KER_SAI2,                0x7C8, 1),
    CKC_GATE(            CKC_PERIPH_SAI3,             "periph_sai3",             CKC_KER_SAI3_SAI4,           0x7CC, 1),
    CKC_GATE(            CKC_PERIPH_SAI4,             "periph_sai4",             CKC_KER_SAI3_SAI4,           0x7D0, 1),
    CKC_GATE(            CKC_PERIPH_MDF1,             "periph_mdf1",             CKC_KER_SAI1_MDF1,           0x7D8, 1),
    CKC_GATE(            CKC_PERIPH_ADF1,             "periph_adf1",             CKC_KER_ADF1,                0x7DC, 1),
    CKC_GATE(            CKC_PERIPH_FDCAN,            "periph_fdcan",            CKC_KER_FDCAN,               0x7E0, 1),
    CKC_GATE(            CKC_PERIPH_HDP,              "periph_hdp",              CKC_ICN_APB3,                0x7E4, 1),
    CKC_GATE(            CKC_PERIPH_ADC12,            "periph_adc12",            CKC_ADC12_SEL,               0x7E8, 1),
    CKC_GATE(            CKC_PERIPH_ADC3,             "periph_adc3",             CKC_ADC3_SEL,                0x7EC, 1),
    CKC_GATE(            CKC_PERIPH_ETH1_MAC,         "periph_eth1_mac",         CKC_ICN_LS_MCU,              0x7F0, 1),
    CKC_GATE(            CKC_PERIPH_ETH1,             "periph_eth1",             CKC_KER_ETH1_ETHSW,          0x7F0, 5),
    CKC_GATE(            CKC_PERIPH_ETH1_TX,          "periph_eth1_tx",          CKC_KER_ETH1_ETHSW,          0x7F0, 8),
    CKC_GATE(            CKC_PERIPH_ETH1_RX,          "periph_eth1_rx",          CKC_KER_ETH1_ETHSW,          0x7F0, 10),
    CKC_GATE(            CKC_PERIPH_ETH2_MAC,         "periph_eth2_mac",         CKC_ICN_LS_MCU,              0x7F4, 1),
    CKC_GATE(            CKC_PERIPH_ETH2,             "periph_eth2",             CKC_KER_ETH2,                0x7F4, 5),
    CKC_GATE(            CKC_PERIPH_ETH2_TX,          "periph_eth2_tx",          CKC_KER_ETH2,                0x7F4, 8),
    CKC_GATE(            CKC_PERIPH_ETH2_RX,          "periph_eth2_rx",          CKC_KER_ETH2,                0x7F4, 10),
    CKC_GATE(            CKC_PERIPH_USBH,             "periph_usbh",             CKC_ICN_HSL,                 0x7FC, 1),
    CKC_GATE(            CKC_PERIPH_USB2PHY1,         "periph_usb2phy1",         CKC_USB2PHY1_SEL,            0x800, 1),
    CKC_GATE(            CKC_PERIPH_USB2PHY2,         "periph_usb2phy2",         CKC_USB2PHY2_SEL,            0x804, 1),
    CKC_GATE(            CKC_PERIPH_USB3DR,           "periph_usb3dr",           CKC_ICN_HSL,                 0x808, 1),
    CKC_GATE(            CKC_PERIPH_USB3PCIEPHY,      "periph_usb3pciephy",      CKC_USB3PCIEPHY_SEL,         0x80C, 1),
    CKC_GATE(            CKC_PERIPH_PCIE,             "periph_pcie",             CKC_ICN_LS_MCU,              0x810, 1),
    CKC_GATE(            CKC_PERIPH_UCPD,             "periph_ucpd",             CKC_KER_USBTC,               0x814, 1),
    CKC_GATE(            CKC_PERIPH_ETHSW_MAC,        "periph_ethsw_mac",        CKC_ICN_LS_MCU,              0x818, 1),
    CKC_GATE(            CKC_PERIPH_ETHSW,            "periph_ethsw",            CKC_KER_ETH1_ETHSW,          0x818, 5),
    CKC_GATE(            CKC_PERIPH_ETHSW_REF,        "periph_ethsw_ref",        CKC_KER_ETHSWREF,            0x818, 21),
    CKC_GATE(            CKC_PERIPH_ETHSWACM,         "periph_ethswacm",         CKC_ICN_LS_MCU,              0x81C, 1),
    CKC_GATE(            CKC_PERIPH_ETHSWACMMSG,      "periph_ethswacmmsg",      CKC_ICN_LS_MCU,              0x820, 1),
    CKC_GATE(            CKC_PERIPH_STGEN,            "periph_stgen",            CKC_KER_STGEN,               0x824, 1),
    CKC_GATE(            CKC_PERIPH_SDMMC1,           "periph_sdmmc1",           CKC_KER_SDMMC1,              0x830, 1),
    CKC_GATE(            CKC_PERIPH_SDMMC2,           "periph_sdmmc2",           CKC_KER_SDMMC2,              0x834, 1),
    CKC_GATE(            CKC_PERIPH_SDMMC3,           "periph_sdmmc3",           CKC_KER_SDMMC3,              0x838, 1),
    CKC_GATE(            CKC_PERIPH_GPU,              "periph_gpu",              CKC_ICN_M_GPU,               0x83C, 1),
    CKC_GATE(            CKC_PERIPH_LTDC,             "periph_ltdc",             CKC_KER_LTDC,                0x840, 1),
    CKC_GATE(            CKC_PERIPH_DSI,              "periph_dsi",              CKC_DSIPHY_SEL,              0x844, 1),
    CKC_GATE(            CKC_PERIPH_LVDS,             "periph_lvds",             CKC_LVDSPHY_SEL,             0x850, 1),
    CKC_GATE(            CKC_PERIPH_CSI,              "periph_csi",              CKC_KER_CSITXESC,            0x858, 1),
    CKC_GATE(            CKC_PERIPH_DCMIPP,           "periph_dcmipp",           CKC_KER_DCMIPP,              0x85C, 1),
    CKC_GATE(            CKC_PERIPH_CCI,              "periph_cci",              CKC_ICN_LS_MCU,              0x860, 1),
    CKC_GATE(            CKC_PERIPH_VDEC,             "periph_vdec",             CKC_ICN_APB4,                0x864, 1),
    CKC_GATE(            CKC_PERIPH_VENC,             "periph_venc",             CKC_ICN_APB4,                0x868, 1),
    CKC_GATE(            CKC_PERIPH_RNG,              "periph_rng",              CKC_ICN_LS_MCU,              0x870, 1),
    CKC_GATE(            CKC_PERIPH_PKA,              "periph_pka",              CKC_ICN_LS_MCU,              0x874, 1),
    CKC_GATE(            CKC_PERIPH_SAES,             "periph_saes",             CKC_ICN_DDR,                 0x878, 1),
    CKC_GATE(            CKC_PERIPH_HASH,             "periph_hash",             CKC_ICN_LS_MCU,              0x87C, 1),
    CKC_GATE(            CKC_PERIPH_CRYP1,            "periph_cryp1",            CKC_ICN_LS_MCU,              0x880, 1),
    CKC_GATE(            CKC_PERIPH_CRYP2,            "periph_cryp2",            CKC_ICN_LS_MCU,              0x884, 1),
    CKC_GATE(            CKC_PERIPH_IWDG1,            "periph_iwdg1",            CKC_LSI,                     0x888, 1),
    CKC_GATE(            CKC_PERIPH_IWDG2,            "periph_iwdg2",            CKC_LSI,                     0x88C, 1),
    CKC_GATE(            CKC_PERIPH_IWDG3,            "periph_iwdg3",            CKC_LSI,                     0x890, 1),
    CKC_GATE(            CKC_PERIPH_IWDG4,            "periph_iwdg4",            CKC_LSI,                     0x894, 1),
    CKC_GATE(            CKC_PERIPH_IWDG5,            "periph_iwdg5",            CKC_LSI,                     0x898, 1),
    CKC_GATE(            CKC_PERIPH_WWDG1,            "periph_wwdg1",            CKC_ICN_APB3,                0x89C, 1),
    CKC_GATE(            CKC_PERIPH_WWDG2,            "periph_wwdg2",            CKC_ICN_LS_MCU,              0x8A0, 1),
    CKC_GATE(            CKC_PERIPH_VREFBUF,          "periph_vrefbuf",          CKC_ICN_APB3,                0x8A8, 1),
    CKC_GATE(            CKC_PERIPH_DTS,              "periph_dts",              CKC_DTS_SEL,                 0x8AC, 1),
    CKC_GATE(            CKC_PERIPH_CRC,              "periph_crc",              CKC_ICN_LS_MCU,              0x8B4, 1),
    CKC_GATE(            CKC_PERIPH_SERC,             "periph_serc",             CKC_ICN_APB3,                0x8B8, 1),
    CKC_GATE(            CKC_PERIPH_OSPIIOM,          "periph_ospiiom",          CKC_ICN_LS_MCU,              0x8BC, 1),
    CKC_GATE(            CKC_PERIPH_GICV2M,           "periph_gicv2m",           CKC_ICN_APB4,                0x8C0, 1),
    CKC_GATE(            CKC_PERIPH_I3C1,             "periph_i3c1",             CKC_KER_I2C1_I2C2_I3C1_I3C2, 0x8C8, 1),
    CKC_GATE(            CKC_PERIPH_I3C2,             "periph_i3c2",             CKC_KER_I2C1_I2C2_I3C1_I3C2, 0x8CC, 1),
    CKC_GATE(            CKC_PERIPH_I3C3,             "periph_i3c3",             CKC_KER_I2C3_I2C5_I3C3,      0x8D0, 1),
    CKC_GATE(            CKC_PERIPH_I3C4,             "periph_i3c4",             CKC_KER_I3C4,                0x8D4, 1),
};
