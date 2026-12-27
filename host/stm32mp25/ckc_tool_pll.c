// SPDX-License-Identifier: BSD-3-Clause
/* STM32MP23/25 PLL settings as the tools see them. */

#include "ckc_clock.h"
#include "ckc_target_pll_spec.h"
#include "ckc_tool_internal.h"

#define FIELD(_name, _kind, _size, _min, _max) \
    { #_name, CKC_TOOL_PLL_FIELD_##_kind, offsetof(union ckc_pll_config, fracpll._name), _size, \
      _min, _max }

#define SPREAD_STEP 1000 /* 0.1 % in units of 0.0001 % */

/* PLL1 has the first four only. */
#define CKC_NUM_CPUPLL_FIELDS 4U

static const struct ckc_tool_pll_field ckc_fracpll_fields[] = {
    FIELD(fbdiv, RATIO, 2, CKC_PLL_FBDIV_MIN, CKC_PLL_FBDIV_MAX),
    FIELD(refdiv, REF_DIV, 1, 1, CKC_PLL_REFDIV_MAX),
    FIELD(postdiv1, RATIO, 1, 1, CKC_PLL_POSTDIV_MAX),
    FIELD(postdiv2, RATIO, 1, 1, CKC_PLL_POSTDIV_MAX),
    FIELD(frac, RATIO, 8, 0, CKC_PLL_FRAC_MAX),
    FIELD(spread_en, SPREAD, 1, 0, 1),
    FIELD(down_spread, SPREAD, 1, 0, 1),
    FIELD(spread, SPREAD, 1, 0, CKC_PLL_SPREAD_MAX),
    FIELD(spread_div, SPREAD, 1, 0, CKC_PLL_SPREAD_DIV_MAX),
};

/* Center spread moves the rate by the depth to both sides. */
static void ckc_fracpll_get_spread(const union ckc_pll_config *config, int64_t ref_rate,
                                   struct ckc_tool_spread *spread)
{
    const struct ckc_fracpll_config *cfg = &config->fracpll;
    int64_t period = (int64_t)CKC_PLL_SPREAD_POINTS * cfg->spread_div * cfg->refdiv;

    spread->enable = cfg->spread_en;
    spread->freq = period ? (uint32_t)(ref_rate / period) : 0;
    spread->depth = (uint32_t)cfg->spread * SPREAD_STEP;
}

static int ckc_fracpll_set_spread(union ckc_pll_config *config, int64_t ref_rate,
                                  const struct ckc_tool_spread *spread)
{
    struct ckc_fracpll_config *cfg = &config->fracpll;
    int64_t steps = ((int64_t)spread->depth + SPREAD_STEP / 2) / SPREAD_STEP;
    int64_t period = (int64_t)CKC_PLL_SPREAD_POINTS * spread->freq * cfg->refdiv;
    int64_t div;

    if (!period || steps > CKC_PLL_SPREAD_MAX) {
        return -ERANGE;
    }

    div = (ref_rate + period / 2) / period;
    div = div > 0 ? div : 1;
    cfg->spread_div = (uint8_t)(div < CKC_PLL_SPREAD_DIV_MAX ? div : CKC_PLL_SPREAD_DIV_MAX);
    cfg->spread = (uint8_t)(spread->depth && !steps ? 1 : steps);

    return 0;
}

/* The manual gives no lock time: clk_sim takes its default. */
const struct ckc_tool_pll_format ckc_host_pll_formats[] = {
    [CKC_PLL_ID_FRACPLL] = {
        .fields = ckc_fracpll_fields,
        .num_fields = sizeof(ckc_fracpll_fields) / sizeof(ckc_fracpll_fields[0]),
        .formula = "fin * (fbdiv + frac / 16777216) / (refdiv * postdiv1 * postdiv2)",
        .get_spread = ckc_fracpll_get_spread,
        .set_spread = ckc_fracpll_set_spread,
    },
    [CKC_PLL_ID_CPUPLL] = {
        .fields = ckc_fracpll_fields,
        .num_fields = CKC_NUM_CPUPLL_FIELDS,
        .formula = "fin * fbdiv / (refdiv * postdiv1 * postdiv2)",
    },
};
