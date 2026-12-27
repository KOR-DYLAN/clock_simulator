// SPDX-License-Identifier: BSD-3-Clause
/* SAMA7G5 PLL settings as the tools see them. */

#include "ckc_clock.h"
#include "ckc_target_pll_spec.h"
#include "ckc_tool_internal.h"

#define FIELD(_name, _kind, _size, _min, _max) \
    { #_name, CKC_TOOL_PLL_FIELD_##_kind, offsetof(union ckc_pll_config, fracpll._name), _size, \
      _min, _max }

#define PPM 1000000

static const struct ckc_tool_pll_field ckc_fracpll_fields[] = {
    FIELD(mul, RATIO, 2, 1, CKC_PLL_MUL_MAX),
    FIELD(frac, RATIO, 8, 0, CKC_PLL_FRAC_MAX),
    FIELD(div, RATIO, 2, 1, CKC_PLL_DIV_MAX),
    FIELD(spread_en, SPREAD, 1, 0, 1),
    FIELD(spread_step, SPREAD, 2, 0, CKC_PLL_SPREAD_STEP_MAX),
    FIELD(spread_nstep, SPREAD, 1, 0, CKC_PLL_SPREAD_NSTEP_MAX),
};

static int64_t ckc_fracpll_get_ratio(const struct ckc_fracpll_config *cfg)
{
    return ((int64_t)cfg->mul << CKC_PLL_FRAC_BITS) + cfg->frac;
}

/*
 * One sweep down and up takes 2 * nstep reference cycles and lowers the ratio by up to
 * 64 * step * nstep.
 */
static void ckc_fracpll_get_spread(const union ckc_pll_config *config, int64_t ref_rate,
                                   struct ckc_tool_spread *spread)
{
    const struct ckc_fracpll_config *cfg = &config->fracpll;
    int64_t depth = (int64_t)CKC_PLL_SPREAD_UNIT * cfg->spread_step * cfg->spread_nstep;

    spread->enable = cfg->spread_en;
    spread->freq = cfg->spread_nstep ? (uint32_t)(ref_rate / (2 * cfg->spread_nstep)) : 0;
    spread->depth = (uint32_t)(depth * PPM / ckc_fracpll_get_ratio(cfg));
}

/* a >= 0, b > 0 */
static int64_t ckc_div_nearest(int64_t a, int64_t b)
{
    return (a + b / 2) / b;
}

static int ckc_fracpll_set_spread(union ckc_pll_config *config, int64_t ref_rate,
                                  const struct ckc_tool_spread *spread)
{
    struct ckc_fracpll_config *cfg = &config->fracpll;
    int64_t depth;
    int64_t nstep;
    int64_t step;

    if (spread->depth > PPM) {
        return -ERANGE;
    }

    nstep = ckc_div_nearest(ref_rate, 2 * (int64_t)spread->freq);
    nstep = nstep > 0 ? nstep : 1;
    nstep = nstep < CKC_PLL_SPREAD_NSTEP_MAX ? nstep : CKC_PLL_SPREAD_NSTEP_MAX;

    depth = ckc_fracpll_get_ratio(cfg) * (int64_t)spread->depth / PPM;
    step = ckc_div_nearest(depth, CKC_PLL_SPREAD_UNIT * nstep);
    step = spread->depth && !step ? 1 : step;
    if (step > CKC_PLL_SPREAD_STEP_MAX || CKC_PLL_SPREAD_UNIT * step * nstep > cfg->frac) {
        return -ERANGE;
    }
    cfg->spread_nstep = (uint8_t)nstep;
    cfg->spread_step = (uint16_t)step;

    return 0;
}

const struct ckc_tool_pll_format ckc_host_pll_formats[] = {
    [CKC_PLL_ID_FRACPLL] = {
        .fields = ckc_fracpll_fields,
        .num_fields = sizeof(ckc_fracpll_fields) / sizeof(ckc_fracpll_fields[0]),
        .formula = "fin * (mul + frac / 4194304) / div",
        .lock_us = CKC_PLL_START_US,
        .get_spread = ckc_fracpll_get_spread,
        .set_spread = ckc_fracpll_set_spread,
    },
};
