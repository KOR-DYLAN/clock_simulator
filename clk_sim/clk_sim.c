// SPDX-License-Identifier: BSD-3-Clause
/*
 * Shared library around the simulated clock driver.
 *
 * Compiled once per chip (CLK_SIM_TARGET_NAME, CLK_SIM_ENTRY_NAME) on top of the simulated
 * registers and the tool API of host/. Only the entry point clk_sim_<target>_get_api() is
 * exported; the symbols of the driver stay hidden inside the library.
 */

#include "clk_sim.h"
#include "clk_sim_lock.h"

#include "ckc.h"
#include "ckc_tool.h"
#include "ckc_sim.h"
#include "ckc_host_mmio.h"

#include <stdlib.h>
#include <string.h>

#ifndef CLK_SIM_TARGET_NAME
#error "CLK_SIM_TARGET_NAME must be defined"
#endif
#ifndef CLK_SIM_ENTRY_NAME
#error "CLK_SIM_ENTRY_NAME must be defined"
#endif

#define CLK_SIM_STR_IMPL(x) #x
#define CLK_SIM_STR(x)      CLK_SIM_STR_IMPL(x)

/* What get_version() tells */
#define SIM_VENDOR_ID     138U
#define SIM_MODULE_ID     255U
#define SIM_VERSION_MAJOR 1U
#define SIM_VERSION_MINOR 0U
#define SIM_VERSION_PATCH 0U

#define CLK_SIM_MAX_PARENTS_STACK 64U
#define CLK_SIM_MAX_WRITES_STACK  64U

#define SPREAD_FREQ_DEFAULT 30000U /* Hz */
#define LOCK_DEFAULT_US     1000U  /* lock time, ratio or reference clock unknown */
#define SWITCH_US           1U     /* settle time of anything but a PLL */

/* Problems of this driver, beyond the common ones of clk_sim.h. */
enum {
    SIM_NOMATCH = -6,
    SIM_MMIO = -7,
    SIM_TIMEOUT = -8,
    SIM_PLL_RANGE = -9,
    SIM_PLL_RATE = -10,
    SIM_PLL_SSCG = -11,
    SIM_PLL_LOCK = -12,
    SIM_INTERNAL = -13,
    SIM_MMIO_READBACK = -15
};

/* Beside CLK_SIM_CAP_*: a PLL whose rate is fixed, or set by other software. Only used in here. */
#define SIM_CAP_FIXED 0x80U

/* CLK_SIM_CAP_* and SIM_CAP_FIXED of every node, found out by the first sim_init(). */
static uint8_t *g_caps = NULL;
static uint32_t g_num_caps = 0;
/* Rate of every external clock at power-on, 0 for other nodes; found out together with g_caps. */
static int64_t *g_external_rates = NULL;
static clk_sim_log_fn_t g_log_cb = NULL;
static void *g_log_user = NULL;

static int str_equal(const char *a, const char *b)
{
    if (!a || !b) {
        return 0;
    }
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return (*a == *b);
}

static int32_t map_result(int res)
{
    switch (res) {
    case 0:
        return CLK_SIM_OK;
    case -EPERM:
        return CLK_SIM_ERR;
    case -EINVAL:
        return CLK_SIM_INVAL;
    case -ERANGE:
        return CLK_SIM_RANGE;
    case -ENOENT:
        return CLK_SIM_NODE;
    case -ENODEV:
        return CLK_SIM_PARENT;
    case -ESRCH:
        return SIM_NOMATCH;
    case -ENXIO:
        return SIM_MMIO;
    case -EBUSY:
        return SIM_TIMEOUT;
    case -EDOM:
        return SIM_PLL_RANGE;
    case -EOVERFLOW:
        return SIM_PLL_RATE;
    case -EPROTO:
        return SIM_PLL_SSCG;
    case -ETIMEDOUT:
        return SIM_PLL_LOCK;
    case -ENODATA:
        return SIM_INTERNAL;
    case -EOPNOTSUPP:
        return CLK_SIM_NOTSUP;
    case -EIO:
        return SIM_MMIO_READBACK;
    default:
        return CLK_SIM_ERR;
    }
}

/* Controls of the nodes */

/* The driver refuses every rate, because the node does not have this control. */
static bool refuses_rates(enum ckc_node_id id)
{
    struct ckc_rate_request req;

    memset(&req, 0, sizeof(req));
    req.rate = 1000000000;
    return ckc_determine_rate(id, &req, CLK_SIM_RATE_F_AUTO) == -ENOENT;
}

static uint8_t probe_caps(enum ckc_node_id id)
{
    struct ckc_tool_node_info info;
    uint32_t raw = 0;
    bool on = false;
    uint8_t caps = 0;
    int res;

    if (ckc_get_node_info(id, &info) || ckc_is_reserved_node(id)) {
        return 0;
    }
    if (info.kind == CKC_TOOL_KIND_PLL || info.kind == CKC_TOOL_KIND_EXTERNAL) {
        caps |= CLK_SIM_CAP_RATE;
    }
    if (info.kind == CKC_TOOL_KIND_PLL && refuses_rates(id)) {
        caps |= SIM_CAP_FIXED;
    }
    if (!ckc_mux_get_value(id, &raw)) {
        caps |= CLK_SIM_CAP_PARENT;
    }
    /* -ENODATA: a divider that makes no clock until it is set */
    res = ckc_div_get_value(id, &raw);
    if (!res || res == -ENODATA) {
        caps |= CLK_SIM_CAP_DIV;
    }
    /* a node that always runs reports so, but refuses to be set */
    if (!ckc_get_enable(id, &on) && !ckc_set_enable(id, on)) {
        caps |= CLK_SIM_CAP_ENABLE;
    }
    return caps;
}

static bool is_fixed_pll(uint32_t node_id)
{
    return node_id < g_num_caps && (g_caps[node_id] & SIM_CAP_FIXED) != 0;
}

static bool is_external(enum ckc_node_id id)
{
    struct ckc_tool_node_info info;

    return !ckc_get_node_info(id, &info) && info.kind == CKC_TOOL_KIND_EXTERNAL;
}

static void save_external_rates(uint32_t count)
{
    uint32_t i;

    g_external_rates = (int64_t *)calloc(count, sizeof(*g_external_rates));
    for (i = 0; g_external_rates && i < count; i++) {
        if (is_external((enum ckc_node_id)i)) {
            (void)ckc_get_rate((enum ckc_node_id)i, &g_external_rates[i]);
        }
    }
}

/* ckc_init() does this for some of the external clocks only. */
static void restore_external_rates(void)
{
    uint32_t i;

    for (i = 0; g_external_rates && i < g_num_caps; i++) {
        if (is_external((enum ckc_node_id)i)) {
            (void)ckc_set_rate((enum ckc_node_id)i, g_external_rates[i], CLK_SIM_RATE_F_AUTO);
        }
    }
}

/* Parameters: the fields of the PLL configurations, by name */

/* NULL in out for a node that is not a PLL */
static int pll_format_of(uint32_t node_id, const struct ckc_tool_pll_format **out)
{
    struct ckc_tool_node_info info;
    int res = ckc_get_node_info((enum ckc_node_id)node_id, &info);

    *out = res ? NULL : info.pll_format;
    return res;
}

/* NULL in out also for a PLL that cannot be set: it has no parameters */
static int format_of(uint32_t node_id, const struct ckc_tool_pll_format **out)
{
    int res = pll_format_of(node_id, out);

    if (is_fixed_pll(node_id)) {
        *out = NULL;
    }
    return res;
}

static uint32_t field_flags(const struct ckc_tool_pll_field *field)
{
    switch (field->kind) {
    case CKC_TOOL_PLL_FIELD_RATIO:
    case CKC_TOOL_PLL_FIELD_REF_DIV:
        return CLK_SIM_PARAM_F_RATIO;
    case CKC_TOOL_PLL_FIELD_SPREAD:
        return CLK_SIM_PARAM_F_SPREAD;
    default:
        return 0;
    }
}

static void log_trampoline(const char *str)
{
    if (g_log_cb) {
        g_log_cb(str, g_log_user);
    }
}

/* API implementations */

static void sim_init(void)
{
    uint32_t count = 0;
    uint32_t i;

    clk_sim_lock();
    ckc_init();
    if (!g_caps && !ckc_get_num_nodes(&count)) {
        save_external_rates(count);
        g_caps = (uint8_t *)calloc(count, sizeof(*g_caps));
        g_num_caps = g_caps ? count : 0;
        for (i = 0; i < g_num_caps; i++) {
            g_caps[i] = probe_caps((enum ckc_node_id)i);
        }
        /* probing writes registers: back to the power-on state */
        ckc_sim_reset();
        ckc_init();
    }
    clk_sim_unlock();
}

static void sim_reset(void)
{
    clk_sim_lock();
    ckc_sim_reset();
    ckc_init();
    restore_external_rates();
    clk_sim_unlock();
}

static void sim_deinit(void)
{
    /* The driver holds nothing that has to be given back. */
}

static int32_t sim_get_version(clk_sim_version_t *out)
{
    if (!out) {
        return CLK_SIM_INVAL;
    }
    out->vendor_id = SIM_VENDOR_ID;
    out->module_id = SIM_MODULE_ID;
    out->sw_major = SIM_VERSION_MAJOR;
    out->sw_minor = SIM_VERSION_MINOR;
    out->sw_patch = SIM_VERSION_PATCH;

    return CLK_SIM_OK;
}

static int32_t sim_get_num_nodes(uint32_t *out_count)
{
    uint32_t count = 0;
    int res;

    if (!out_count) {
        return CLK_SIM_INVAL;
    }
    clk_sim_lock();
    res = ckc_get_num_nodes(&count);
    clk_sim_unlock();

    if (!res) {
        *out_count = count;
    }
    return map_result(res);
}

static int32_t sim_get_node_info(uint32_t node_id, clk_sim_node_info_t *out_info)
{
    struct ckc_tool_node_info info;
    int res;
    bool reserved = false;

    if (!out_info) {
        return CLK_SIM_INVAL;
    }
    clk_sim_lock();
    res = ckc_get_node_info((enum ckc_node_id)node_id, &info);
    if (!res) {
        reserved = ckc_is_reserved_node((enum ckc_node_id)node_id);
    }
    clk_sim_unlock();

    if (!res) {
        out_info->name = info.name;
        out_info->caps = node_id < g_num_caps ? g_caps[node_id] & ~SIM_CAP_FIXED : 0;
        out_info->block_id = (uint32_t)info.block_id;
        out_info->num_parents = (uint32_t)info.num_parents;
        out_info->is_reserved = reserved ? 1 : 0;
    }
    return map_result(res);
}

static int32_t sim_find_node(const char *name, uint32_t *out_node_id)
{
    uint32_t count = 0;
    uint32_t i;
    int res;

    if (!name || !out_node_id) {
        return CLK_SIM_INVAL;
    }

    clk_sim_lock();
    res = ckc_get_num_nodes(&count);
    if (!res) {
        res = -ENOENT;
        for (i = 0; i < count; i++) {
            const char *n = ckc_get_name((enum ckc_node_id)i);
            if (str_equal(n, name)) {
                *out_node_id = i;
                res = 0;
                break;
            }
        }
    }
    clk_sim_unlock();

    return map_result(res);
}

static int32_t sim_determine_rate(uint32_t node_id, uint32_t flags, clk_sim_rate_req_t *req)
{
    struct ckc_rate_request ckc_req;
    int res;

    if (!req) {
        return CLK_SIM_INVAL;
    }

    ckc_req.rate = req->rate;
    ckc_req.min_rate = req->min_rate;
    ckc_req.max_rate = req->max_rate;
    ckc_req.best_parent_id = (enum ckc_node_id)0;
    ckc_req.best_parent_rate = 0;

    clk_sim_lock();
    res = ckc_determine_rate((enum ckc_node_id)node_id, &ckc_req, flags);
    clk_sim_unlock();

    if (!res) {
        req->rate = ckc_req.rate;
        req->min_rate = ckc_req.min_rate;
        req->max_rate = ckc_req.max_rate;
        req->best_parent_id = (uint32_t)ckc_req.best_parent_id;
        req->best_parent_rate = ckc_req.best_parent_rate;
    }
    return map_result(res);
}

static int32_t sim_set_rate(uint32_t node_id, int64_t rate, uint32_t flags)
{
    int res;

    clk_sim_lock();
    res = ckc_set_rate((enum ckc_node_id)node_id, rate, flags);
    clk_sim_unlock();
    return map_result(res);
}

static int32_t sim_parent_to_rate_flags(uint32_t node_id, uint32_t parent_id, uint32_t *out_flags)
{
    uint32_t flags = 0;
    int res;

    if (!out_flags) {
        return CLK_SIM_INVAL;
    }
    clk_sim_lock();
    res = ckc_parent_to_rate_flags((enum ckc_node_id)node_id, (enum ckc_node_id)parent_id, &flags);
    clk_sim_unlock();

    if (!res) {
        *out_flags = flags;
    }
    return map_result(res);
}

static int32_t sim_get_rate(uint32_t node_id, int64_t *out_rate)
{
    int64_t rate = 0;
    int res;

    if (!out_rate) {
        return CLK_SIM_INVAL;
    }
    clk_sim_lock();
    res = ckc_get_rate((enum ckc_node_id)node_id, &rate);
    clk_sim_unlock();

    if (!res) {
        *out_rate = rate;
    }
    return map_result(res);
}

static int32_t sim_set_parent(uint32_t node_id, uint32_t parent_id)
{
    int res;

    clk_sim_lock();
    res = ckc_set_parent((enum ckc_node_id)node_id, (enum ckc_node_id)parent_id);
    clk_sim_unlock();
    return map_result(res);
}

static int32_t sim_get_parent(uint32_t node_id, uint32_t *out_parent_id)
{
    enum ckc_node_id pid = (enum ckc_node_id)0;
    int res;

    if (!out_parent_id) {
        return CLK_SIM_INVAL;
    }
    clk_sim_lock();
    res = ckc_get_parent((enum ckc_node_id)node_id, &pid);
    clk_sim_unlock();

    if (!res) {
        *out_parent_id = (uint32_t)pid;
    }
    return map_result(res);
}

static int32_t sim_get_possible_parents(uint32_t node_id, uint32_t *out_parent_ids,
                                        uint32_t capacity, uint32_t *out_count)
{
    enum ckc_node_id ids[CLK_SIM_MAX_PARENTS_STACK];
    uint16_t max_cnt = capacity < CLK_SIM_MAX_PARENTS_STACK ? (uint16_t)capacity
                                                            : (uint16_t)CLK_SIM_MAX_PARENTS_STACK;
    uint16_t num = 0;
    uint16_t i;
    int res;

    if (!out_parent_ids || !out_count) {
        return CLK_SIM_INVAL;
    }
    clk_sim_lock();
    res = ckc_get_possible_parents((enum ckc_node_id)node_id, ids, max_cnt, &num);
    clk_sim_unlock();

    if (!res) {
        for (i = 0; i < num; i++) {
            out_parent_ids[i] = (uint32_t)ids[i];
        }
        *out_count = (uint32_t)num;
    }
    return map_result(res);
}

static int32_t sim_set_enable(uint32_t node_id, uint8_t enable)
{
    int res;

    clk_sim_lock();
    res = ckc_set_enable((enum ckc_node_id)node_id, enable != 0);
    clk_sim_unlock();
    return map_result(res);
}

static int32_t sim_get_enable(uint32_t node_id, uint8_t *out_enable)
{
    bool en = false;
    int res;

    if (!out_enable) {
        return CLK_SIM_INVAL;
    }
    clk_sim_lock();
    res = ckc_get_enable((enum ckc_node_id)node_id, &en);
    clk_sim_unlock();

    if (!res) {
        *out_enable = en ? 1 : 0;
    }
    return map_result(res);
}

static int takes_rate(enum ckc_node_id id, int64_t rate)
{
    struct ckc_rate_request req;

    memset(&req, 0, sizeof(req));
    req.rate = rate;
    return !ckc_determine_rate(id, &req, 0);
}

/*
 * Not every driver tells the range of a PLL, but it refuses rates outside. Finds the lowest and
 * the highest rate that is taken; there are no gaps between them. Writes no registers.
 */
static int probe_rate_range(enum ckc_node_id id, int64_t *out_min, int64_t *out_max)
{
    const int64_t limit = 1LL << 40; /* far above any clock */
    int64_t inside = 1LL << 20;
    int64_t low;
    int64_t high;

    while (inside < limit && !takes_rate(id, inside)) {
        inside *= 2;
    }
    if (inside >= limit || takes_rate(id, limit)) {
        return 0;
    }
    /* `low` is refused, `high` is taken */
    low = 0;
    high = inside;
    while ((high - low) > 1LL) {
        int64_t mid = low + ((high - low) / 2);

        if (takes_rate(id, mid)) {
            high = mid;
        } else {
            low = mid;
        }
    }
    *out_min = high;
    /* `low` is taken, `high` is refused */
    low = inside;
    high = limit;
    while ((high - low) > 1LL) {
        int64_t mid = low + ((high - low) / 2);

        if (takes_rate(id, mid)) {
            low = mid;
        } else {
            high = mid;
        }
    }
    *out_max = low;
    return 1;
}

static int32_t sim_get_rate_range(uint32_t node_id, int64_t *out_min, int64_t *out_max)
{
    int64_t min = 0;
    int64_t max = 0;
    int min_res;
    int max_res;

    if (!out_min || !out_max) {
        return CLK_SIM_INVAL;
    }
    *out_min = 0;
    *out_max = 0;
    if (is_fixed_pll(node_id)) {
        return CLK_SIM_NODE;
    }
    clk_sim_lock();
    min_res = ckc_pll_get_min_rate((enum ckc_node_id)node_id, &min);
    max_res = ckc_pll_get_max_rate((enum ckc_node_id)node_id, &max);
    if (min_res == -EOPNOTSUPP && max_res == -EOPNOTSUPP &&
        probe_rate_range((enum ckc_node_id)node_id, &min, &max)) {
        min_res = 0;
        max_res = 0;
    }
    clk_sim_unlock();

    *out_min = min_res == 0 ? min : 0;
    *out_max = max_res == 0 ? max : 0;
    return (min_res == 0 || max_res == 0) ? CLK_SIM_OK : map_result(max_res);
}

static int32_t sim_get_num_params(uint32_t node_id, uint32_t *out_count)
{
    const struct ckc_tool_pll_format *format;
    int res;

    if (!out_count) {
        return CLK_SIM_INVAL;
    }
    res = format_of(node_id, &format);

    *out_count = format ? format->num_fields : 0;
    return map_result(res);
}

/* The field at an index, or NULL with the status that tells why */
static const struct ckc_tool_pll_field *field_at(uint32_t node_id, uint32_t index, int32_t *status)
{
    const struct ckc_tool_pll_format *format;
    int res = format_of(node_id, &format);

    *status = res ? map_result(res) : CLK_SIM_RANGE;
    if (!format || index >= format->num_fields) {
        return NULL;
    }
    *status = CLK_SIM_OK;
    return &format->fields[index];
}

static int32_t sim_get_param_info(uint32_t node_id, uint32_t index, clk_sim_param_info_t *out_info)
{
    const struct ckc_tool_pll_field *field;
    int32_t status;

    if (!out_info) {
        return CLK_SIM_INVAL;
    }
    field = field_at(node_id, index, &status);
    if (field) {
        out_info->name = field->name;
        out_info->flags = field_flags(field);
    }
    return status;
}

static int32_t sim_get_param_range(uint32_t node_id, uint32_t index, int64_t *out_min,
                                   int64_t *out_max)
{
    const struct ckc_tool_pll_field *field;
    int32_t status;

    if (!out_min || !out_max) {
        return CLK_SIM_INVAL;
    }
    field = field_at(node_id, index, &status);
    if (field) {
        *out_min = field->min;
        *out_max = field->max;
    }
    return status;
}

static int32_t sim_get_params(uint32_t node_id, int64_t *out_values, uint32_t count)
{
    const struct ckc_tool_pll_format *format;
    union ckc_pll_config cfg;
    int res;
    uint32_t i;

    if (!out_values) {
        return CLK_SIM_INVAL;
    }
    res = format_of(node_id, &format);
    if (res) {
        return map_result(res);
    }
    if (!format) {
        return CLK_SIM_NODE;
    }
    if (format->num_fields != count) {
        return CLK_SIM_INVAL;
    }

    memset(&cfg, 0, sizeof(cfg));
    clk_sim_lock();
    res = ckc_pll_get_config((enum ckc_node_id)node_id, &cfg);
    clk_sim_unlock();
    if (res) {
        return map_result(res);
    }

    for (i = 0; i < count; i++) {
        out_values[i] = ckc_tool_pll_load_field(&cfg, &format->fields[i]);
    }
    return CLK_SIM_OK;
}

static int32_t sim_set_params(uint32_t node_id, const int64_t *values, uint32_t count)
{
    const struct ckc_tool_pll_format *format;
    union ckc_pll_config cfg;
    int res;
    uint32_t i;

    if (!values) {
        return CLK_SIM_INVAL;
    }
    res = format_of(node_id, &format);
    if (res) {
        return map_result(res);
    }
    if (!format) {
        return CLK_SIM_NODE;
    }
    if (format->num_fields != count) {
        return CLK_SIM_INVAL;
    }

    memset(&cfg, 0, sizeof(cfg));
    for (i = 0; i < count; i++) {
        if (values[i] < format->fields[i].min || values[i] > format->fields[i].max) {
            return CLK_SIM_RANGE;
        }
        ckc_tool_pll_store_field(&cfg, &format->fields[i], values[i]);
    }

    clk_sim_lock();
    res = ckc_pll_set_config((enum ckc_node_id)node_id, &cfg);
    clk_sim_unlock();
    return map_result(res);
}

/* Configuration and reference clock of a PLL; call with the lock held. */
static int load_pll(uint32_t node_id, union ckc_pll_config *cfg, int64_t *ref_hz)
{
    enum ckc_node_id ref = (enum ckc_node_id)0;
    int res;

    memset(cfg, 0, sizeof(*cfg));
    *ref_hz = 0;
    res = ckc_pll_get_config((enum ckc_node_id)node_id, cfg);
    if (!res) {
        res = ckc_get_parent((enum ckc_node_id)node_id, &ref);
    }
    if (!res) {
        res = ckc_get_rate(ref, ref_hz);
    }
    return res;
}

static int32_t sim_get_spread(uint32_t node_id, uint8_t *out_on, uint32_t *out_freq,
                              uint32_t *out_depth)
{
    const struct ckc_tool_pll_format *format;
    struct ckc_tool_spread spread;
    union ckc_pll_config cfg;
    int64_t hz = 0;
    int res;

    if (!out_on || !out_freq || !out_depth) {
        return CLK_SIM_INVAL;
    }
    *out_on = 0;
    *out_freq = 0;
    *out_depth = 0;

    res = format_of(node_id, &format);
    if (!res && (!format || !format->get_spread)) {
        return CLK_SIM_NODE;
    }
    if (!res) {
        clk_sim_lock();
        res = load_pll(node_id, &cfg, &hz);
        clk_sim_unlock();
    }
    if (res) {
        return map_result(res);
    }

    memset(&spread, 0, sizeof(spread));
    format->get_spread(&cfg, hz, &spread);
    *out_on = spread.enable ? 1 : 0;
    *out_freq = spread.freq;
    *out_depth = spread.depth;
    return CLK_SIM_OK;
}

static int32_t sim_set_spread(uint32_t node_id, uint32_t freq, uint32_t depth)
{
    const struct ckc_tool_pll_format *format;
    struct ckc_tool_spread spread;
    union ckc_pll_config cfg;
    int64_t hz = 0;
    int res;

    res = format_of(node_id, &format);
    if (!res && (!format || !format->set_spread)) {
        return CLK_SIM_NODE;
    }
    if (res) {
        return map_result(res);
    }

    memset(&spread, 0, sizeof(spread));
    spread.freq = freq != 0 ? freq : SPREAD_FREQ_DEFAULT;
    spread.depth = depth;

    clk_sim_lock();
    res = load_pll(node_id, &cfg, &hz);
    if (!res) {
        res = format->set_spread(&cfg, hz, &spread);
    }
    if (!res) {
        res = ckc_pll_set_config((enum ckc_node_id)node_id, &cfg);
    }
    clk_sim_unlock();
    return map_result(res);
}

static const char *sim_get_rate_formula(uint32_t node_id)
{
    const struct ckc_tool_pll_format *format;

    return !format_of(node_id, &format) && format ? format->formula : NULL;
}

/* PLLs: the longest lock time. Everything else follows within a few cycles. */
static int32_t sim_get_settle_time(uint32_t node_id, uint32_t *out_us)
{
    const struct ckc_tool_pll_format *format;
    union ckc_pll_config cfg;
    int64_t cycles;
    int64_t hz = 0;
    int64_t div = 1;
    int res;
    uint32_t i;

    if (!out_us) {
        return CLK_SIM_INVAL;
    }
    res = pll_format_of(node_id, &format);
    if (res) {
        return map_result(res);
    }
    if (!format) {
        *out_us = SWITCH_US;
        return CLK_SIM_OK;
    }

    *out_us = format->lock_us;
    if (format->lock_cycles == 0) {
        if (format->lock_us == 0) {
            *out_us = LOCK_DEFAULT_US;
        }
        return CLK_SIM_OK;
    }

    clk_sim_lock();
    res = load_pll(node_id, &cfg, &hz);
    clk_sim_unlock();
    for (i = 0; i < format->num_fields; i++) {
        if (format->fields[i].kind == CKC_TOOL_PLL_FIELD_REF_DIV) {
            div = ckc_tool_pll_load_field(&cfg, &format->fields[i]);
        }
    }
    if (res || div <= 0 || hz <= 0) {
        *out_us = LOCK_DEFAULT_US;
        return CLK_SIM_OK;
    }
    cycles = (int64_t)format->lock_cycles * div;
    *out_us += (uint32_t)(((cycles * 1000000) + hz - 1) / hz);
    return CLK_SIM_OK;
}

static int32_t sim_mux_set_value(uint32_t node_id, uint32_t value)
{
    int res;

    clk_sim_lock();
    res = ckc_mux_set_value((enum ckc_node_id)node_id, value);
    clk_sim_unlock();
    return map_result(res);
}

static int32_t sim_mux_get_value(uint32_t node_id, uint32_t *out_value)
{
    uint32_t val = 0;
    int res;

    if (!out_value) {
        return CLK_SIM_INVAL;
    }
    clk_sim_lock();
    res = ckc_mux_get_value((enum ckc_node_id)node_id, &val);
    clk_sim_unlock();

    if (!res) {
        *out_value = val;
    }
    return map_result(res);
}

static int32_t sim_div_set_value(uint32_t node_id, uint32_t value)
{
    int res;

    clk_sim_lock();
    res = ckc_div_set_value((enum ckc_node_id)node_id, value);
    clk_sim_unlock();
    return map_result(res);
}

static int32_t sim_div_get_value(uint32_t node_id, uint32_t *out_value)
{
    uint32_t val = 0;
    int res;

    if (!out_value) {
        return CLK_SIM_INVAL;
    }
    clk_sim_lock();
    res = ckc_div_get_value((enum ckc_node_id)node_id, &val);
    clk_sim_unlock();

    if (!res) {
        *out_value = val;
    }
    return map_result(res);
}

static int32_t sim_get_sfr_block_info(uint32_t block_id, clk_sim_sfr_block_info_t *out_info)
{
    struct ckc_tool_sfr_block_info info;
    int res;

    if (!out_info) {
        return CLK_SIM_INVAL;
    }
    clk_sim_lock();
    res = ckc_get_sfr_block_info((enum ckc_sfr_block_id)block_id, &info);
    clk_sim_unlock();

    if (!res) {
        out_info->alias = info.alias;
        out_info->title = info.title;
        out_info->reg_map_name = info.reg_map_name;
    }
    return map_result(res);
}

static int32_t sim_get_mmio_path_info(uint32_t path_id, clk_sim_mmio_path_info_t *out_info)
{
    struct ckc_tool_mmio_path_info info;
    int res;

    if (!out_info) {
        return CLK_SIM_INVAL;
    }
    clk_sim_lock();
    res = ckc_get_mmio_path_info(path_id, &info);
    clk_sim_unlock();

    if (!res) {
        out_info->name = info.name;
        out_info->alias = info.alias;
    }
    return map_result(res);
}

static int32_t sim_get_sfr_size(uint32_t block_id, uint32_t *out_size)
{
    uint32_t sz = 0;
    int res;

    if (!out_size) {
        return CLK_SIM_INVAL;
    }
    clk_sim_lock();
    res = ckc_get_sfr_size((enum ckc_sfr_block_id)block_id, &sz);
    clk_sim_unlock();

    if (!res) {
        *out_size = sz;
    }
    return map_result(res);
}

static int32_t sim_load_sfr_image(uint32_t block_id, const uint8_t *data, uint32_t size)
{
    int res;

    clk_sim_lock();
    res = ckc_load_sfr_image((enum ckc_sfr_block_id)block_id, data, size);
    clk_sim_unlock();
    return map_result(res);
}

static int32_t sim_get_sfr_base(uint32_t block_id, uint32_t path_id, uint64_t *out_base)
{
    struct ckc_tool_mmio_path_info path;
    uint32_t size = 0;
    int res;

    if (!out_base) {
        return CLK_SIM_INVAL;
    }
    clk_sim_lock();
    res = ckc_get_sfr_size((enum ckc_sfr_block_id)block_id, &size);
    if (!res) {
        res = ckc_get_mmio_path_info(path_id, &path);
    }
    if (!res) {
        *out_base = (uint64_t)ckc_mmio_get_phys((enum ckc_sfr_block_id)block_id,
                                                path_id);
    }
    clk_sim_unlock();
    return map_result(res);
}

static int32_t sim_read_sfr(uint32_t block_id, uint32_t offset, uint32_t *out_value)
{
    uintptr_t base;
    uint32_t size = 0;
    int res;

    if (!out_value || (offset & 3) != 0) {
        return CLK_SIM_INVAL;
    }
    clk_sim_lock();
    res = ckc_get_sfr_size((enum ckc_sfr_block_id)block_id, &size);
    if (!res && (size < 4 || offset > (size - 4))) {
        res = -ERANGE;
    }
    if (!res) {
        base = ckc_mmio_get_base((enum ckc_sfr_block_id)block_id);
        if (base == 0) {
            res = -ENXIO;
        } else {
            *out_value = (uint32_t)ckc_mmio_read32(base + (uintptr_t)offset);
        }
    }
    clk_sim_unlock();
    return map_result(res);
}

static int32_t sim_write_sfr(uint32_t block_id, uint32_t offset, uint32_t value)
{
    int res;

    clk_sim_lock();
    res = ckc_write_sfr((enum ckc_sfr_block_id)block_id, offset, value);
    clk_sim_unlock();
    return map_result(res);
}

static int32_t sim_setup_clock(uint32_t node_id, int64_t rate, uint32_t *out_source_id)
{
    enum ckc_node_id pll_id = (enum ckc_node_id)0;
    int res;

    clk_sim_lock();
    res = ckc_setup_clock((enum ckc_node_id)node_id, rate, (out_source_id) ? &pll_id : NULL);
    clk_sim_unlock();

    if (!res && out_source_id) {
        *out_source_id = (uint32_t)pll_id;
    }
    return map_result(res);
}

static int32_t sim_setup_source_then_leaf(uint32_t source_id, int64_t source_rate, uint32_t leaf_id,
                                          int64_t leaf_rate)
{
    int res;

    clk_sim_lock();
    res = ckc_setup_pll_then_leaf((enum ckc_node_id)source_id, source_rate,
                                  (enum ckc_node_id)leaf_id, leaf_rate);
    clk_sim_unlock();
    return map_result(res);
}

static int32_t sim_dump_node_regs(uint32_t node_id, uint32_t path_id, clk_sim_reg_write_t *writes,
                                  uint32_t capacity, uint32_t *out_count)
{
    struct ckc_tool_reg_write buf[CLK_SIM_MAX_WRITES_STACK];
    uint32_t cap = capacity < CLK_SIM_MAX_WRITES_STACK ? capacity : CLK_SIM_MAX_WRITES_STACK;
    uint32_t cnt = 0;
    uint32_t i;
    int res;

    if (!writes || !out_count) {
        return CLK_SIM_INVAL;
    }
    clk_sim_lock();
    res =
        ckc_dump_node_regs((enum ckc_node_id)node_id, path_id, buf, cap, &cnt);
    clk_sim_unlock();

    if (!res) {
        for (i = 0; i < cnt; i++) {
            writes[i].node_id = (uint32_t)buf[i].node_id;
            writes[i].block_id = (uint32_t)buf[i].block_id;
            writes[i].phys_addr = buf[i].phys_addr;
            writes[i].offset = buf[i].offset;
            writes[i].value = buf[i].value;
            writes[i].clock_name = buf[i].clock_name;
            writes[i].reg_name = buf[i].reg_name;
        }
        *out_count = cnt;
    }
    return map_result(res);
}

static int32_t sim_format_reg_detail(const clk_sim_reg_write_t *write, char *buf, uint32_t buf_size)
{
    struct ckc_tool_reg_write ckc_w;
    int res;

    if (!write || !buf) {
        return CLK_SIM_INVAL;
    }
    ckc_w.node_id = (enum ckc_node_id)write->node_id;
    ckc_w.block_id = (enum ckc_sfr_block_id)write->block_id;
    ckc_w.phys_addr = write->phys_addr;
    ckc_w.offset = write->offset;
    ckc_w.value = write->value;
    ckc_w.clock_name = write->clock_name;
    ckc_w.reg_name = write->reg_name;

    clk_sim_lock();
    res = ckc_format_reg_detail(&ckc_w, buf, buf_size);
    clk_sim_unlock();
    return map_result(res);
}

static void sim_set_log_callback(clk_sim_log_fn_t cb, void *user_data)
{
    clk_sim_lock();
    g_log_cb = cb;
    g_log_user = user_data;
    ckc_set_log_hook((cb) ? log_trampoline : NULL);
    clk_sim_unlock();
}

static int32_t sim_show_clock_summary(const char *name, uint32_t block_id)
{
    int res;

    clk_sim_lock();
    res = ckc_show_clock_summary(name, (enum ckc_sfr_block_id)block_id);
    clk_sim_unlock();
    return map_result(res);
}

static const char *sim_status_string(int32_t status)
{
    switch (status) {
    case CLK_SIM_OK:
        return "OK";
    case CLK_SIM_ERR:
        return "refused by the driver";
    case CLK_SIM_INVAL:
        return "invalid argument";
    case CLK_SIM_RANGE:
        return "value out of range";
    case CLK_SIM_NODE:
        return "the node does not have this setting";
    case CLK_SIM_PARENT:
        return "the input cannot be used, or is not running";
    case SIM_NOMATCH:
        return "no setting gives this rate";
    case SIM_MMIO:
        return "register access failed";
    case SIM_TIMEOUT:
        return "timed out";
    case SIM_PLL_RANGE:
        return "a field or the reference clock of the PLL is out of range";
    case SIM_PLL_RATE:
        return "the PLL cannot run at this rate";
    case SIM_PLL_SSCG:
        return "the PLL cannot make this spread spectrum modulation";
    case SIM_PLL_LOCK:
        return "the PLL does not lock";
    case SIM_INTERNAL:
        return "the clock has no valid rate";
    case CLK_SIM_NOTSUP:
        return "not supported";
    case SIM_MMIO_READBACK:
        return "a register did not keep its value";
    default:
        return "unknown error";
    }
}

static const clk_sim_api_t g_api = {
    .abi_version = CLK_SIM_ABI_VERSION,
    .struct_size = (uint32_t)sizeof(clk_sim_api_t),
    .chipset_name = CLK_SIM_STR(CLK_SIM_TARGET_NAME),
    .init = sim_init,
    .deinit = sim_deinit,
    .get_version = sim_get_version,
    .get_num_nodes = sim_get_num_nodes,
    .get_node_info = sim_get_node_info,
    .find_node = sim_find_node,
    .determine_rate = sim_determine_rate,
    .set_rate = sim_set_rate,
    .parent_to_rate_flags = sim_parent_to_rate_flags,
    .get_rate = sim_get_rate,
    .set_parent = sim_set_parent,
    .get_parent = sim_get_parent,
    .get_possible_parents = sim_get_possible_parents,
    .set_enable = sim_set_enable,
    .get_enable = sim_get_enable,
    .get_rate_range = sim_get_rate_range,
    .get_num_params = sim_get_num_params,
    .get_param_info = sim_get_param_info,
    .get_params = sim_get_params,
    .set_params = sim_set_params,
    .get_settle_time = sim_get_settle_time,
    .mux_set_value = sim_mux_set_value,
    .mux_get_value = sim_mux_get_value,
    .div_set_value = sim_div_set_value,
    .div_get_value = sim_div_get_value,
    .get_sfr_block_info = sim_get_sfr_block_info,
    .get_mmio_path_info = sim_get_mmio_path_info,
    .get_sfr_size = sim_get_sfr_size,
    .load_sfr_image = sim_load_sfr_image,
    .write_sfr = sim_write_sfr,
    .setup_clock = sim_setup_clock,
    .setup_source_then_leaf = sim_setup_source_then_leaf,
    .dump_node_regs = sim_dump_node_regs,
    .format_reg_detail = sim_format_reg_detail,
    .set_log_callback = sim_set_log_callback,
    .show_clock_summary = sim_show_clock_summary,
    .status_string = sim_status_string,
    .get_param_range = sim_get_param_range,
    .get_spread = sim_get_spread,
    .set_spread = sim_set_spread,
    .get_rate_formula = sim_get_rate_formula,
    .get_sfr_base = sim_get_sfr_base,
    .read_sfr = sim_read_sfr,
    .reset = sim_reset,
};

CLK_SIM_EXPORT const clk_sim_api_t *CLK_SIM_ENTRY_NAME(void);
CLK_SIM_EXPORT const clk_sim_api_t *CLK_SIM_ENTRY_NAME(void)
{
    return &g_api;
}
