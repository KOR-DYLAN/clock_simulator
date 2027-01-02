// SPDX-License-Identifier: BSD-3-Clause
/* SAMA7G5 clock tree. */

#include "ckc_clock.h"
#include "ckc_target_offset.h"

/* PMC node with a source select. The bit member tells which of the clocks of a type it is. */
#define CKC_DECLARE_PMC(_id, _name, _type, _parents, _offset, _bit, _sfr_type) \
    [_id] = { .src.parents = (_parents), \
              .offset = (_offset), \
              .type = (uint8_t)(_type), \
              .block_id = (uint8_t)PMC__SFR, \
              .num_parents = (uint8_t)CKC_ARRAY_LEN(_parents), \
              .sfr_type = (_sfr_type), \
              .bit = (_bit), \
              CKC_NODE_NAME(_name) }

#define CKC_DECLARE_FRACPLL(_id, _name, _parent, _pll) \
    CKC_DECLARE_SINGLE(_id, _name, CKC_CLK_TYPE_PLL, PMC__SFR, _parent, PMC_PLL_CTRL0, \
                       CKC_PLL_ID_FRACPLL, _pll)

#define CKC_DECLARE_MCK(_id, _name, _parents, _mck) \
    CKC_DECLARE_PMC(_id, _name, CKC_CLK_TYPE_MCK, _parents, PMC_MCR, _mck, 0)

#define CKC_DECLARE_PCK(_id, _name, _pck) \
    CKC_DECLARE_PMC(_id, _name, CKC_CLK_TYPE_PCK, ckc_pck_parents, PMC_PCK(_pck), _pck, 0)

#define CKC_DECLARE_PERIPH(_id, _name, _parent, _pid) \
    CKC_DECLARE_SINGLE(_id, _name, CKC_CLK_TYPE_GATE, PMC__SFR, _parent, PMC_PCR, 0, _pid)

#define CKC_DECLARE_GCLK(_id, _name, _parents, _pid, _max) \
    CKC_DECLARE_PMC(_id, _name, CKC_CLK_TYPE_GCLK, _parents, PMC_PCR, _pid, _max)

static int64_t ckc_main_xtal_rate = CKC_MAIN_XTAL_RATE;

/* Indexed by SCKC_CR.TD_OSCSEL */
static const enum ckc_node_id ckc_td_slck_parents[] = {
    CKC_SLOW_RC,
    CKC_XTAL32K,
};

/* Indexed by CKGR_MOR.MOSCSEL */
static const enum ckc_node_id ckc_mainck_parents[] = {
    CKC_MAIN_RC,
    CKC_MAIN_XTAL,
};

/* Indexed by PMC_CPU_CKR.CSS */
static const enum ckc_node_id ckc_fclk_parents[] = {
    CKC_SLOW_RC,
    CKC_MAINCK,
    CKC_CPUPLL,
    CKC_SYSPLL,
};

/* Indexed by the CSS field of PMC_MCR, PMC_PCKx or PMC_PCR, which have the same values */
static const enum ckc_node_id ckc_mck1_mck4_parents[] = {
    CKC_SLOW_RC,
    CKC_NO_PARENT,
    CKC_MAINCK,
    CKC_MCK0,
    CKC_NO_PARENT,
    CKC_SYSPLL,
};

static const enum ckc_node_id ckc_mck3_parents[] = {
    CKC_SLOW_RC,
    CKC_NO_PARENT,
    CKC_MAINCK,
    CKC_MCK0,
    CKC_NO_PARENT,
    CKC_SYSPLL,
    CKC_DDRPLL,
    CKC_IMGPLL,
};

static const enum ckc_node_id ckc_pck_parents[] = {
    CKC_SLOW_RC,
    CKC_TD_SLCK,
    CKC_MAINCK,
    CKC_MCK0,
    CKC_NO_PARENT,
    CKC_SYSPLL,
    CKC_DDRPLL,
    CKC_IMGPLL,
    CKC_BAUDPLL,
    CKC_AUDIOPLL,
    CKC_ETHPLL,
};

static const enum ckc_node_id ckc_gclk_sys_baud_audio_parents[] = {
    CKC_SLOW_RC,
    CKC_TD_SLCK,
    CKC_MAINCK,
    CKC_MCK0,
    CKC_NO_PARENT,
    CKC_SYSPLL,
    CKC_NO_PARENT,
    CKC_NO_PARENT,
    CKC_BAUDPLL,
    CKC_AUDIOPLL,
};

static const enum ckc_node_id ckc_gclk_sys_ddr_audio_parents[] = {
    CKC_SLOW_RC,
    CKC_TD_SLCK,
    CKC_MAINCK,
    CKC_MCK0,
    CKC_NO_PARENT,
    CKC_SYSPLL,
    CKC_DDRPLL,
    CKC_NO_PARENT,
    CKC_NO_PARENT,
    CKC_AUDIOPLL,
};

static const enum ckc_node_id ckc_gclk_sys_audio_parents[] = {
    CKC_SLOW_RC,
    CKC_TD_SLCK,
    CKC_MAINCK,
    CKC_MCK0,
    CKC_NO_PARENT,
    CKC_SYSPLL,
    CKC_NO_PARENT,
    CKC_NO_PARENT,
    CKC_NO_PARENT,
    CKC_AUDIOPLL,
};

static const enum ckc_node_id ckc_gclk_sys_img_parents[] = {
    CKC_SLOW_RC,
    CKC_TD_SLCK,
    CKC_MAINCK,
    CKC_MCK0,
    CKC_NO_PARENT,
    CKC_SYSPLL,
    CKC_NO_PARENT,
    CKC_IMGPLL,
};

static const enum ckc_node_id ckc_gclk_sys_baud_parents[] = {
    CKC_SLOW_RC,
    CKC_TD_SLCK,
    CKC_MAINCK,
    CKC_MCK0,
    CKC_NO_PARENT,
    CKC_SYSPLL,
    CKC_NO_PARENT,
    CKC_NO_PARENT,
    CKC_BAUDPLL,
};

static const enum ckc_node_id ckc_gclk_eth_parents[] = {
    CKC_SLOW_RC,
    CKC_TD_SLCK,
    CKC_MAINCK,
    CKC_MCK0,
    CKC_NO_PARENT,
    CKC_NO_PARENT,
    CKC_NO_PARENT,
    CKC_NO_PARENT,
    CKC_NO_PARENT,
    CKC_NO_PARENT,
    CKC_ETHPLL,
};

static const enum ckc_node_id ckc_gclk_audio_eth_parents[] = {
    CKC_SLOW_RC,
    CKC_TD_SLCK,
    CKC_MAINCK,
    CKC_MCK0,
    CKC_NO_PARENT,
    CKC_NO_PARENT,
    CKC_NO_PARENT,
    CKC_NO_PARENT,
    CKC_NO_PARENT,
    CKC_AUDIOPLL,
    CKC_ETHPLL,
};

static const enum ckc_node_id ckc_gclk_sys_img_baud_audio_eth_parents[] = {
    CKC_SLOW_RC,
    CKC_TD_SLCK,
    CKC_MAINCK,
    CKC_MCK0,
    CKC_NO_PARENT,
    CKC_SYSPLL,
    CKC_NO_PARENT,
    CKC_IMGPLL,
    CKC_BAUDPLL,
    CKC_AUDIOPLL,
    CKC_ETHPLL,
};

static const enum ckc_node_id ckc_gclk_sys_img_baud_eth_parents[] = {
    CKC_SLOW_RC,
    CKC_TD_SLCK,
    CKC_MAINCK,
    CKC_MCK0,
    CKC_NO_PARENT,
    CKC_SYSPLL,
    CKC_NO_PARENT,
    CKC_IMGPLL,
    CKC_BAUDPLL,
    CKC_NO_PARENT,
    CKC_ETHPLL,
};

static const enum ckc_node_id ckc_gclk_slow_parents[] = {
    CKC_SLOW_RC,
    CKC_TD_SLCK,
};

const struct ckc_clock ckc_clock_table[NUM_CKC_NODE] = {
    CKC_DECLARE_FIXED(   CKC_SLOW_RC,          "slow_rc",          32000),
    CKC_DECLARE_FIXED(   CKC_XTAL32K,          "xtal32k",          32768),
    CKC_DECLARE_FIXED(   CKC_MAIN_RC,          "main_rc",          12000000),
    CKC_DECLARE_EXTERNAL(CKC_MAIN_XTAL,        "main_xtal",        &ckc_main_xtal_rate),

    CKC_DECLARE_SELECT(  CKC_TD_SLCK,          "td_slck",          CKC_CLK_TYPE_OSC_MUX, SCKC__SFR, ckc_td_slck_parents, SCKC_CR,       0),
    CKC_DECLARE_SELECT(  CKC_MAINCK,           "mainck",           CKC_CLK_TYPE_OSC_MUX, PMC__SFR,  ckc_mainck_parents,  CKGR_MOR,      0),

    CKC_DECLARE_FRACPLL( CKC_CPUPLL,           "cpupll",           CKC_MAINCK,    0),
    CKC_DECLARE_FRACPLL( CKC_SYSPLL,           "syspll",           CKC_MAINCK,    1),
    CKC_DECLARE_FRACPLL( CKC_DDRPLL,           "ddrpll",           CKC_MAINCK,    2),
    CKC_DECLARE_FRACPLL( CKC_IMGPLL,           "imgpll",           CKC_MAINCK,    3),
    CKC_DECLARE_FRACPLL( CKC_BAUDPLL,          "baudpll",          CKC_MAINCK,    4),
    CKC_DECLARE_FRACPLL( CKC_AUDIOPLL,         "audiopll",         CKC_MAIN_XTAL, 5),
    CKC_DECLARE_FRACPLL( CKC_ETHPLL,           "ethpll",           CKC_MAIN_XTAL, 6),
    CKC_DECLARE_SINGLE(  CKC_AUDIOPLL_IO,      "audiopll_io",      CKC_CLK_TYPE_PLL_IO,  PMC__SFR,  CKC_AUDIOPLL,        PMC_PLL_CTRL0, 0, 5),

    CKC_DECLARE_PMC(     CKC_FCLK,             "fclk",             CKC_CLK_TYPE_FCLK,    ckc_fclk_parents, PMC_CPU_CKR, 0, 0),
    CKC_DECLARE_SINGLE(  CKC_CPU_CLK,          "cpu_clk",          CKC_CLK_TYPE_RATIO,   PMC__SFR,  CKC_FCLK,            PMC_CPU_RATIO, 0, 0),
    CKC_DECLARE_SINGLE(  CKC_MCK0,             "mck0",             CKC_CLK_TYPE_MDIV,    PMC__SFR,  CKC_FCLK,            PMC_CPU_CKR,   0, 0),
    CKC_DECLARE_MCK(     CKC_MCK1,             "mck1",             ckc_mck1_mck4_parents, 1),
    CKC_DECLARE_SINGLE(  CKC_MCK2,             "mck2",             CKC_CLK_TYPE_LINK,    PMC__SFR,  CKC_DDRPLL,          PMC_MCR,       0, 2),
    CKC_DECLARE_MCK(     CKC_MCK3,             "mck3",             ckc_mck3_parents,      3),
    CKC_DECLARE_MCK(     CKC_MCK4,             "mck4",             ckc_mck1_mck4_parents, 4),

    CKC_DECLARE_PCK(     CKC_PCK0,             "pck0",             0),
    CKC_DECLARE_PCK(     CKC_PCK1,             "pck1",             1),
    CKC_DECLARE_PCK(     CKC_PCK2,             "pck2",             2),
    CKC_DECLARE_PCK(     CKC_PCK3,             "pck3",             3),
    CKC_DECLARE_PCK(     CKC_PCK4,             "pck4",             4),
    CKC_DECLARE_PCK(     CKC_PCK5,             "pck5",             5),
    CKC_DECLARE_PCK(     CKC_PCK6,             "pck6",             6),
    CKC_DECLARE_PCK(     CKC_PCK7,             "pck7",             7),

    CKC_DECLARE_PERIPH(  CKC_PERIPH_PIOA,      "periph_pioa",      CKC_MCK0, 11),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_SFR,       "periph_sfr",       CKC_MCK1, 19),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_HSMC,      "periph_hsmc",      CKC_MCK1, 21),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_XDMAC0,    "periph_xdmac0",    CKC_MCK1, 22),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_XDMAC1,    "periph_xdmac1",    CKC_MCK1, 23),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_XDMAC2,    "periph_xdmac2",    CKC_MCK1, 24),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_ACC,       "periph_acc",       CKC_MCK1, 25),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_AES,       "periph_aes",       CKC_MCK1, 27),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_TZAESBASC, "periph_tzaesbasc", CKC_MCK1, 28),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_ASRC,      "periph_asrc",      CKC_MCK1, 30),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_CPKCC,     "periph_cpkcc",     CKC_MCK0, 32),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_CSI,       "periph_csi",       CKC_MCK3, 33),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_CSI2DC,    "periph_csi2dc",    CKC_MCK3, 34),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_EIC,       "periph_eic",       CKC_MCK1, 37),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_FLEXCOM0,  "periph_flexcom0",  CKC_MCK1, 38),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_FLEXCOM1,  "periph_flexcom1",  CKC_MCK1, 39),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_FLEXCOM2,  "periph_flexcom2",  CKC_MCK1, 40),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_FLEXCOM3,  "periph_flexcom3",  CKC_MCK1, 41),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_FLEXCOM4,  "periph_flexcom4",  CKC_MCK1, 42),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_FLEXCOM5,  "periph_flexcom5",  CKC_MCK1, 43),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_FLEXCOM6,  "periph_flexcom6",  CKC_MCK1, 44),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_FLEXCOM7,  "periph_flexcom7",  CKC_MCK1, 45),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_FLEXCOM8,  "periph_flexcom8",  CKC_MCK1, 46),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_FLEXCOM9,  "periph_flexcom9",  CKC_MCK1, 47),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_FLEXCOM10, "periph_flexcom10", CKC_MCK1, 48),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_FLEXCOM11, "periph_flexcom11", CKC_MCK1, 49),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_GMAC0,     "periph_gmac0",     CKC_MCK1, 51),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_GMAC1,     "periph_gmac1",     CKC_MCK1, 52),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_ICM,       "periph_icm",       CKC_MCK1, 55),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_ISC,       "periph_isc",       CKC_MCK3, 56),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_I2SMCC0,   "periph_i2smcc0",   CKC_MCK1, 57),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_I2SMCC1,   "periph_i2smcc1",   CKC_MCK1, 58),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_MCAN0,     "periph_mcan0",     CKC_MCK1, 61),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_MCAN1,     "periph_mcan1",     CKC_MCK1, 62),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_MCAN2,     "periph_mcan2",     CKC_MCK1, 63),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_MCAN3,     "periph_mcan3",     CKC_MCK1, 64),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_MCAN4,     "periph_mcan4",     CKC_MCK1, 65),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_MCAN5,     "periph_mcan5",     CKC_MCK1, 66),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_PDMC0,     "periph_pdmc0",     CKC_MCK1, 68),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_PDMC1,     "periph_pdmc1",     CKC_MCK1, 69),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_PIT64B0,   "periph_pit64b0",   CKC_MCK1, 70),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_PIT64B1,   "periph_pit64b1",   CKC_MCK1, 71),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_PIT64B2,   "periph_pit64b2",   CKC_MCK1, 72),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_PIT64B3,   "periph_pit64b3",   CKC_MCK1, 73),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_PIT64B4,   "periph_pit64b4",   CKC_MCK1, 74),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_PIT64B5,   "periph_pit64b5",   CKC_MCK1, 75),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_PWM,       "periph_pwm",       CKC_MCK1, 77),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_QSPI0,     "periph_qspi0",     CKC_MCK1, 78),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_QSPI1,     "periph_qspi1",     CKC_MCK1, 79),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_SDMMC0,    "periph_sdmmc0",    CKC_MCK1, 80),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_SDMMC1,    "periph_sdmmc1",    CKC_MCK1, 81),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_SDMMC2,    "periph_sdmmc2",    CKC_MCK1, 82),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_SHA,       "periph_sha",       CKC_MCK1, 83),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_SPDIFRX,   "periph_spdifrx",   CKC_MCK1, 84),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_SPDIFTX,   "periph_spdiftx",   CKC_MCK1, 85),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_SSC0,      "periph_ssc0",      CKC_MCK1, 86),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_SSC1,      "periph_ssc1",      CKC_MCK1, 87),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_TC0_CH0,   "periph_tc0_ch0",   CKC_MCK1, 88),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_TC0_CH1,   "periph_tc0_ch1",   CKC_MCK1, 89),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_TC0_CH2,   "periph_tc0_ch2",   CKC_MCK1, 90),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_TC1_CH0,   "periph_tc1_ch0",   CKC_MCK1, 91),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_TC1_CH1,   "periph_tc1_ch1",   CKC_MCK1, 92),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_TC1_CH2,   "periph_tc1_ch2",   CKC_MCK1, 93),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_TCPCA,     "periph_tcpca",     CKC_MCK1, 94),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_TCPCB,     "periph_tcpcb",     CKC_MCK1, 95),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_TDES,      "periph_tdes",      CKC_MCK1, 96),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_TRNG,      "periph_trng",      CKC_MCK1, 97),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_TZAESB,    "periph_tzaesb",    CKC_MCK1, 98),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_UDPHSA,    "periph_udphsa",    CKC_MCK1, 104),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_UDPHSB,    "periph_udphsb",    CKC_MCK1, 105),
    CKC_DECLARE_PERIPH(  CKC_PERIPH_UHPHS,     "periph_uhphs",     CKC_MCK1, 106),

    CKC_DECLARE_GCLK(    CKC_GCLK_ADC,         "gclk_adc",         ckc_gclk_sys_baud_audio_parents,         26, 100),
    CKC_DECLARE_GCLK(    CKC_GCLK_ARM,         "gclk_arm",         ckc_gclk_sys_ddr_audio_parents,          29, 50),
    CKC_DECLARE_GCLK(    CKC_GCLK_ASRC,        "gclk_asrc",        ckc_gclk_sys_audio_parents,              30, 200),
    CKC_DECLARE_GCLK(    CKC_GCLK_CSI,         "gclk_csi",         ckc_gclk_sys_img_parents,                33, 27),
    CKC_DECLARE_GCLK(    CKC_GCLK_FLEXCOM0,    "gclk_flexcom0",    ckc_gclk_sys_baud_parents,               38, CKC_GCLK_MAX_MCK1_3),
    CKC_DECLARE_GCLK(    CKC_GCLK_FLEXCOM1,    "gclk_flexcom1",    ckc_gclk_sys_baud_parents,               39, CKC_GCLK_MAX_MCK1_3),
    CKC_DECLARE_GCLK(    CKC_GCLK_FLEXCOM2,    "gclk_flexcom2",    ckc_gclk_sys_baud_parents,               40, CKC_GCLK_MAX_MCK1_3),
    CKC_DECLARE_GCLK(    CKC_GCLK_FLEXCOM3,    "gclk_flexcom3",    ckc_gclk_sys_baud_parents,               41, CKC_GCLK_MAX_MCK1_3),
    CKC_DECLARE_GCLK(    CKC_GCLK_FLEXCOM4,    "gclk_flexcom4",    ckc_gclk_sys_baud_parents,               42, CKC_GCLK_MAX_MCK1_3),
    CKC_DECLARE_GCLK(    CKC_GCLK_FLEXCOM5,    "gclk_flexcom5",    ckc_gclk_sys_baud_parents,               43, CKC_GCLK_MAX_MCK1_3),
    CKC_DECLARE_GCLK(    CKC_GCLK_FLEXCOM6,    "gclk_flexcom6",    ckc_gclk_sys_baud_parents,               44, CKC_GCLK_MAX_MCK1_3),
    CKC_DECLARE_GCLK(    CKC_GCLK_FLEXCOM7,    "gclk_flexcom7",    ckc_gclk_sys_baud_parents,               45, CKC_GCLK_MAX_MCK1_3),
    CKC_DECLARE_GCLK(    CKC_GCLK_FLEXCOM8,    "gclk_flexcom8",    ckc_gclk_sys_baud_parents,               46, CKC_GCLK_MAX_MCK1_3),
    CKC_DECLARE_GCLK(    CKC_GCLK_FLEXCOM9,    "gclk_flexcom9",    ckc_gclk_sys_baud_parents,               47, CKC_GCLK_MAX_MCK1_3),
    CKC_DECLARE_GCLK(    CKC_GCLK_FLEXCOM10,   "gclk_flexcom10",   ckc_gclk_sys_baud_parents,               48, CKC_GCLK_MAX_MCK1_3),
    CKC_DECLARE_GCLK(    CKC_GCLK_FLEXCOM11,   "gclk_flexcom11",   ckc_gclk_sys_baud_parents,               49, CKC_GCLK_MAX_MCK1_3),
    CKC_DECLARE_GCLK(    CKC_GCLK_GMAC0,       "gclk_gmac0",       ckc_gclk_eth_parents,                    51, 125),
    CKC_DECLARE_GCLK(    CKC_GCLK_GMAC1,       "gclk_gmac1",       ckc_gclk_eth_parents,                    52, 50),
    CKC_DECLARE_GCLK(    CKC_GCLK_GMAC0_TSU,   "gclk_gmac0_tsu",   ckc_gclk_audio_eth_parents,              53, 200),
    CKC_DECLARE_GCLK(    CKC_GCLK_GMAC1_TSU,   "gclk_gmac1_tsu",   ckc_gclk_audio_eth_parents,              54, 200),
    CKC_DECLARE_GCLK(    CKC_GCLK_I2SMCC0,     "gclk_i2smcc0",     ckc_gclk_sys_audio_parents,              57, 100),
    CKC_DECLARE_GCLK(    CKC_GCLK_I2SMCC1,     "gclk_i2smcc1",     ckc_gclk_sys_audio_parents,              58, 100),
    CKC_DECLARE_GCLK(    CKC_GCLK_MCAN0,       "gclk_mcan0",       ckc_gclk_sys_baud_parents,               61, 80),
    CKC_DECLARE_GCLK(    CKC_GCLK_MCAN1,       "gclk_mcan1",       ckc_gclk_sys_baud_parents,               62, 80),
    CKC_DECLARE_GCLK(    CKC_GCLK_MCAN2,       "gclk_mcan2",       ckc_gclk_sys_baud_parents,               63, 80),
    CKC_DECLARE_GCLK(    CKC_GCLK_MCAN3,       "gclk_mcan3",       ckc_gclk_sys_baud_parents,               64, 80),
    CKC_DECLARE_GCLK(    CKC_GCLK_MCAN4,       "gclk_mcan4",       ckc_gclk_sys_baud_parents,               65, 80),
    CKC_DECLARE_GCLK(    CKC_GCLK_MCAN5,       "gclk_mcan5",       ckc_gclk_sys_baud_parents,               66, 80),
    CKC_DECLARE_GCLK(    CKC_GCLK_PDMC0,       "gclk_pdmc0",       ckc_gclk_sys_audio_parents,              68, 50),
    CKC_DECLARE_GCLK(    CKC_GCLK_PDMC1,       "gclk_pdmc1",       ckc_gclk_sys_audio_parents,              69, 50),
    CKC_DECLARE_GCLK(    CKC_GCLK_PIT64B0,     "gclk_pit64b0",     ckc_gclk_sys_img_baud_audio_eth_parents, 70, CKC_GCLK_MAX_MCK1_3),
    CKC_DECLARE_GCLK(    CKC_GCLK_PIT64B1,     "gclk_pit64b1",     ckc_gclk_sys_img_baud_audio_eth_parents, 71, CKC_GCLK_MAX_MCK1_3),
    CKC_DECLARE_GCLK(    CKC_GCLK_PIT64B2,     "gclk_pit64b2",     ckc_gclk_sys_img_baud_audio_eth_parents, 72, CKC_GCLK_MAX_MCK1_3),
    CKC_DECLARE_GCLK(    CKC_GCLK_PIT64B3,     "gclk_pit64b3",     ckc_gclk_sys_img_baud_audio_eth_parents, 73, CKC_GCLK_MAX_MCK1_3),
    CKC_DECLARE_GCLK(    CKC_GCLK_PIT64B4,     "gclk_pit64b4",     ckc_gclk_sys_img_baud_audio_eth_parents, 74, CKC_GCLK_MAX_MCK1_3),
    CKC_DECLARE_GCLK(    CKC_GCLK_PIT64B5,     "gclk_pit64b5",     ckc_gclk_sys_img_baud_audio_eth_parents, 75, CKC_GCLK_MAX_MCK1_3),
    CKC_DECLARE_GCLK(    CKC_GCLK_QSPI0,       "gclk_qspi0",       ckc_gclk_sys_baud_parents,               78, 200),
    CKC_DECLARE_GCLK(    CKC_GCLK_QSPI1,       "gclk_qspi1",       ckc_gclk_sys_baud_parents,               79, 200),
    CKC_DECLARE_GCLK(    CKC_GCLK_SDMMC0,      "gclk_sdmmc0",      ckc_gclk_sys_img_baud_eth_parents,       80, 208),
    CKC_DECLARE_GCLK(    CKC_GCLK_SDMMC1,      "gclk_sdmmc1",      ckc_gclk_sys_img_baud_eth_parents,       81, 208),
    CKC_DECLARE_GCLK(    CKC_GCLK_SDMMC2,      "gclk_sdmmc2",      ckc_gclk_sys_img_baud_eth_parents,       82, 208),
    CKC_DECLARE_GCLK(    CKC_GCLK_SPDIFRX,     "gclk_spdifrx",     ckc_gclk_sys_audio_parents,              84, 150),
    CKC_DECLARE_GCLK(    CKC_GCLK_SPDIFTX,     "gclk_spdiftx",     ckc_gclk_sys_audio_parents,              85, 25),
    CKC_DECLARE_GCLK(    CKC_GCLK_TC0_CH0,     "gclk_tc0_ch0",     ckc_gclk_sys_img_baud_audio_eth_parents, 88, CKC_GCLK_MAX_MCK1_3),
    CKC_DECLARE_GCLK(    CKC_GCLK_TC1_CH0,     "gclk_tc1_ch0",     ckc_gclk_sys_img_baud_audio_eth_parents, 91, CKC_GCLK_MAX_MCK1_3),
    CKC_DECLARE_GCLK(    CKC_GCLK_TCPCA,       "gclk_tcpca",       ckc_gclk_slow_parents,                   94, CKC_GCLK_MAX_NONE),
    CKC_DECLARE_GCLK(    CKC_GCLK_TCPCB,       "gclk_tcpcb",       ckc_gclk_slow_parents,                   95, CKC_GCLK_MAX_NONE),
};
