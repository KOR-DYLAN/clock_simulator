// SPDX-License-Identifier: BSD-3-Clause
/* Public API: argument checks in front of the chip code. */

#include "ckc_core.h"
#include "ckc.h"
#include "ckc_access.h"
#include "ckc_clock.h"
#include "ckc_pll.h"
#include "ckc_target.h"
#include "ckc_trace.h"
#include "ckc_trace_bus.h"

static void (*ckc_delay_us_hook)(uint32_t us);
static const struct ckc_lock_ops *ckc_active_lock;

/**
 * ckc_init() - Initialize the driver
 *
 * Call it once, before anything but ckc_set_delay_us_hook() and ckc_set_lock_ops().
 */
void ckc_init(void)
{
    ckc_trace_call("ckc_init");
    ckc_trace_run();
    ckc_target_init();
    ckc_trace_result("ckc_init", 0);
}

/**
 * ckc_set_delay_us_hook() - Register the delay used for PLL lock and settle waits
 * @hook: Waits for at least the given number of microseconds, or NULL for no wait
 */
void ckc_set_delay_us_hook(void (*hook)(uint32_t us))
{
    ckc_delay_us_hook = hook;
}

/**
 * ckc_set_lock_ops() - Register the lock around register changes
 * @ops: Lock functions, which must stay valid, or NULL for no lock
 *
 * It is the lock of the resets in rst.h as well. Needed when several tasks, interrupts or cores
 * call the driver. Do not change it while the driver is in use. Calls that change the same node or
 * PLL must still not overlap.
 */
void ckc_set_lock_ops(const struct ckc_lock_ops *ops)
{
    ckc_active_lock = ops;
}

void ckc_lock(void)
{
    if (ckc_active_lock != NULL) {
        ckc_active_lock->lock();
    }
}

void ckc_unlock(void)
{
    if (ckc_active_lock != NULL) {
        ckc_active_lock->unlock();
    }
}

void ckc_delay_us(uint32_t us)
{
    if (ckc_delay_us_hook != NULL) {
        ckc_trace_delay(us);
        ckc_delay_us_hook(us);
        ckc_trace_delay_done();
    }
}

/* Before a change; an unknown node gets its error from the change itself. */
static int ckc_open_node(enum ckc_node_id node_id)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);

    return (clk != NULL) ? ckc_access_open(clk->block_id) : 0;
}

/**
 * ckc_determine_rate() - Find the rate a node can reach, without changing the hardware
 * @node_id: Clock node
 * @request: Requested rate in; best rate and parent out
 * @flags: CKC_RATE_F_*
 *
 * Return: 0 or a negative error code.
 */
int ckc_determine_rate(enum ckc_node_id node_id, struct ckc_rate_request *request, uint32_t flags)
{
    int ret;

    if (request == NULL) {
        ret = -EINVAL;
    } else if (request->rate < 0) {
        ret = -ERANGE;
    } else {
        ret = ckc_target_determine_rate(node_id, request, flags);
    }

    return ret;
}

/**
 * ckc_set_rate() - Set the rate of a node
 * @node_id: Clock node; see ckc.h for a PLL that is in use
 * @rate: Rate in Hz
 * @flags: CKC_RATE_F_*
 *
 * The clocks behind the node change with it, and may become faster than they can take: see ckc.h
 * for what the caller must do first.
 *
 * Return: 0 or a negative error code.
 */
int ckc_set_rate(enum ckc_node_id node_id, int64_t rate, uint32_t flags)
{
    int ret;

    ckc_trace_clock("ckc_set_rate", node_id);
    ckc_trace_dec("rate", rate);
    ckc_trace_hex("flags", flags);
    ckc_trace_run();

    ret = (rate < 0) ? -ERANGE : ckc_open_node(node_id);
    if (ret == 0) {
        ret = ckc_target_set_rate(node_id, rate, flags);
    }

    ckc_trace_clock_result("ckc_set_rate", node_id, ret);

    return ret;
}

/**
 * ckc_get_rate() - Get the current rate of a node
 * @node_id: Clock node
 * @rate: Rate in Hz
 *
 * Return: 0 or a negative error code.
 */
int ckc_get_rate(enum ckc_node_id node_id, int64_t *rate)
{
    int ret;

    if (rate == NULL) {
        ret = -EINVAL;
    } else {
        ret = ckc_target_get_rate(node_id, rate);
    }

    return ret;
}

/**
 * ckc_parent_to_rate_flags() - Get the rate flags that select a parent
 * @node_id: Clock node
 * @parent_id: Parent node
 * @flags: CKC_RATE_F_*; CKC_RATE_F_AUTO for a node without a source select
 *
 * Return: 0 or a negative error code.
 */
int ckc_parent_to_rate_flags(enum ckc_node_id node_id, enum ckc_node_id parent_id, uint32_t *flags)
{
    int ret;

    if (flags == NULL) {
        ret = -EINVAL;
    } else {
        ret = ckc_target_parent_to_rate_flags(node_id, parent_id, flags);
    }

    return ret;
}

/**
 * ckc_set_parent() - Select the parent of a node
 * @node_id: Clock node
 * @parent_id: New parent
 *
 * Return: 0 or a negative error code.
 */
int ckc_set_parent(enum ckc_node_id node_id, enum ckc_node_id parent_id)
{
    int ret;

    ckc_trace_clock("ckc_set_parent", node_id);
    ckc_trace_parent(parent_id);
    ckc_trace_run();

    ret = ckc_open_node(node_id);
    if (ret == 0) {
        ret = ckc_target_set_parent(node_id, parent_id);
    }

    ckc_trace_clock_result("ckc_set_parent", node_id, ret);

    return ret;
}

/**
 * ckc_get_parent() - Get the current parent of a node
 * @node_id: Clock node
 * @parent_id: Current parent
 *
 * Return: 0 or a negative error code.
 */
int ckc_get_parent(enum ckc_node_id node_id, enum ckc_node_id *parent_id)
{
    int ret;

    if (parent_id == NULL) {
        ret = -EINVAL;
    } else {
        ret = ckc_target_get_parent(node_id, parent_id);
    }

    return ret;
}

/**
 * ckc_get_possible_parents() - List the parents a node can select
 * @node_id: Clock node
 * @parent_ids: Parents
 * @max_parents: Number of entries in @parent_ids
 * @num_parents: Number of entries written
 *
 * Return: 0, -ERANGE if @parent_ids is too short, or another negative error code.
 */
int ckc_get_possible_parents(enum ckc_node_id node_id, enum ckc_node_id *parent_ids,
                             uint16_t max_parents, uint16_t *num_parents)
{
    int ret;

    if ((parent_ids == NULL) || (num_parents == NULL)) {
        ret = -EINVAL;
    } else {
        ret = ckc_target_get_possible_parents(node_id, parent_ids, max_parents, num_parents);
    }

    return ret;
}

/**
 * ckc_set_enable() - Switch a node on or off
 * @node_id: Clock node; see ckc.h for a PLL that is in use
 * @enable: true to switch it on
 *
 * Return: 0 or a negative error code.
 */
int ckc_set_enable(enum ckc_node_id node_id, bool enable)
{
    int ret;

    ckc_trace_clock("ckc_set_enable", node_id);
    ckc_trace_bool("enable", enable);
    ckc_trace_run();

    ret = ckc_open_node(node_id);
    if (ret == 0) {
        ret = ckc_target_set_enable(node_id, enable);
    }

    ckc_trace_clock_result("ckc_set_enable", node_id, ret);

    return ret;
}

/**
 * ckc_get_enable() - Tell whether a node is on
 * @node_id: Clock node
 * @enable: true while the node is on
 *
 * Return: 0 or a negative error code.
 */
int ckc_get_enable(enum ckc_node_id node_id, bool *enable)
{
    int ret;

    if (enable == NULL) {
        ret = -EINVAL;
    } else {
        ret = ckc_target_get_enable(node_id, enable);
    }

    return ret;
}

/**
 * ckc_is_reserved_node() - Tell whether a node id stands for no clock
 * @node_id: Clock node
 *
 * Return: true for a reserved register bit.
 */
bool ckc_is_reserved_node(enum ckc_node_id node_id)
{
    return ckc_target_is_reserved_node(node_id);
}

#ifdef CONFIG_NODE_NAMES
/**
 * ckc_get_name() - Get the name of a node
 * @node_id: Clock node
 *
 * Return: Name, or NULL for an unknown node.
 */
const char *ckc_get_name(enum ckc_node_id node_id)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);

    return (clk != NULL) ? clk->name : NULL;
}
#endif

/**
 * ckc_pll_set_config() - Program the dividers of a PLL
 * @node_id: PLL node; see ckc.h for a PLL that is in use
 * @config: Dividers
 *
 * Return: 0 or a negative error code.
 */
int ckc_pll_set_config(enum ckc_node_id node_id, const union ckc_pll_config *config)
{
    const struct ckc_clock *clk = ckc_clock_get_typed(node_id, CKC_CLK_TYPE_PLL);
    int ret;

    /* the members of config are up to the chip; the registers show them */
    ckc_trace_clock("ckc_pll_set_config", node_id);
    ckc_trace_run();

    if (config == NULL) {
        ret = -EINVAL;
    } else if (clk == NULL) {
        ret = -ENOENT;
    } else {
        ret = ckc_access_open(clk->block_id);
        if (ret == 0) {
            ret = ckc_pll_clk_set_config(clk, config);
        }
    }

    ckc_trace_clock_result("ckc_pll_set_config", node_id, ret);

    return ret;
}

/**
 * ckc_pll_get_config() - Read the dividers of a PLL
 * @node_id: PLL node
 * @config: Dividers
 *
 * Return: 0 or a negative error code.
 */
int ckc_pll_get_config(enum ckc_node_id node_id, union ckc_pll_config *config)
{
    const struct ckc_clock *clk = ckc_clock_get_typed(node_id, CKC_CLK_TYPE_PLL);
    int ret = 0;

    if (config == NULL) {
        ret = -EINVAL;
    } else if (clk == NULL) {
        ret = -ENOENT;
    } else {
        ckc_pll_clk_get_config(clk, config);
    }

    return ret;
}

/**
 * ckc_pll_set_sscg() - Set the spread spectrum of a PLL
 * @node_id: PLL node; see ckc.h for a PLL that is in use
 * @mod_rate: Modulation rate in 0.001 %, cut to what the PLL can do; 0 turns the modulation off
 * @sel_pf: Spread profile
 *
 * The driver picks a modulation frequency within the limits of the PLL.
 *
 * Return: 0 or a negative error code.
 */
int ckc_pll_set_sscg(enum ckc_node_id node_id, uint32_t mod_rate, uint32_t sel_pf)
{
    const struct ckc_clock *clk = ckc_clock_get_typed(node_id, CKC_CLK_TYPE_PLL);
    int ret = -ENOENT;

    ckc_trace_clock("ckc_pll_set_sscg", node_id);
    ckc_trace_dec("mod_rate", (int64_t)mod_rate);
    ckc_trace_dec("sel_pf", (int64_t)sel_pf);
    ckc_trace_run();

    if (clk != NULL) {
        ret = ckc_access_open(clk->block_id);
        if (ret == 0) {
            ret = ckc_pll_clk_set_sscg(clk, mod_rate, sel_pf);
        }
    }

    ckc_trace_clock_result("ckc_pll_set_sscg", node_id, ret);

    return ret;
}

/**
 * ckc_pll_get_min_rate() - Get the lowest output rate of a PLL
 * @node_id: PLL node
 * @min_rate: Rate in Hz
 *
 * Return: 0 or a negative error code.
 */
int ckc_pll_get_min_rate(enum ckc_node_id node_id, int64_t *min_rate)
{
    const struct ckc_clock *clk = ckc_clock_get_typed(node_id, CKC_CLK_TYPE_PLL);
    int64_t max_rate;
    int ret;

    if (min_rate == NULL) {
        ret = -EINVAL;
    } else if (clk == NULL) {
        ret = -ENOENT;
    } else {
        ret = ckc_pll_clk_get_rate_range(clk, min_rate, &max_rate);
    }

    return ret;
}

/**
 * ckc_pll_get_max_rate() - Get the highest output rate of a PLL
 * @node_id: PLL node
 * @max_rate: Rate in Hz
 *
 * Return: 0 or a negative error code.
 */
int ckc_pll_get_max_rate(enum ckc_node_id node_id, int64_t *max_rate)
{
    const struct ckc_clock *clk = ckc_clock_get_typed(node_id, CKC_CLK_TYPE_PLL);
    int64_t min_rate;
    int ret;

    if (max_rate == NULL) {
        ret = -EINVAL;
    } else if (clk == NULL) {
        ret = -ENOENT;
    } else {
        ret = ckc_pll_clk_get_rate_range(clk, &min_rate, max_rate);
    }

    return ret;
}

/**
 * ckc_mux_set_value() - Write the source select of a node
 * @node_id: Clock node with a source select
 * @value: Source select
 *
 * Return: 0 or a negative error code.
 */
int ckc_mux_set_value(enum ckc_node_id node_id, uint32_t value)
{
    int ret;

    ckc_trace_clock("ckc_mux_set_value", node_id);
    ckc_trace_dec("value", (int64_t)value);
    ckc_trace_run();

    ret = ckc_open_node(node_id);
    if (ret == 0) {
        ret = ckc_target_mux_set_value(node_id, value);
    }

    ckc_trace_clock_result("ckc_mux_set_value", node_id, ret);

    return ret;
}

/**
 * ckc_mux_get_value() - Read the source select of a node
 * @node_id: Clock node with a source select
 * @value: Source select
 *
 * Return: 0 or a negative error code.
 */
int ckc_mux_get_value(enum ckc_node_id node_id, uint32_t *value)
{
    int ret;

    if (value == NULL) {
        ret = -EINVAL;
    } else {
        ret = ckc_target_mux_get_value(node_id, value);
    }

    return ret;
}

/**
 * ckc_div_set_value() - Write the divider field of a node
 * @node_id: Clock node with a divider
 * @value: Divider field; the source is divided by @value + 1
 *
 * Return: 0 or a negative error code.
 */
int ckc_div_set_value(enum ckc_node_id node_id, uint32_t value)
{
    int ret;

    ckc_trace_clock("ckc_div_set_value", node_id);
    ckc_trace_dec("value", (int64_t)value);
    ckc_trace_run();

    ret = ckc_open_node(node_id);
    if (ret == 0) {
        ret = ckc_target_div_set_value(node_id, value);
    }

    ckc_trace_clock_result("ckc_div_set_value", node_id, ret);

    return ret;
}

/**
 * ckc_div_get_value() - Read the divider field of a node
 * @node_id: Clock node with a divider
 * @value: Divider field; the source is divided by @value + 1
 *
 * Return: 0 or a negative error code.
 */
int ckc_div_get_value(enum ckc_node_id node_id, uint32_t *value)
{
    int ret;

    if (value == NULL) {
        ret = -EINVAL;
    } else {
        ret = ckc_target_div_get_value(node_id, value);
    }

    return ret;
}

/**
 * ckc_gate_set_enable() - Open or close a clock gate
 * @node_id: Gate node
 * @enable: true to let the clock through
 *
 * Return: 0 or a negative error code.
 */
int ckc_gate_set_enable(enum ckc_node_id node_id, bool enable)
{
    int ret;

    ckc_trace_clock("ckc_gate_set_enable", node_id);
    ckc_trace_bool("enable", enable);
    ckc_trace_run();

    ret = ckc_open_node(node_id);
    if (ret == 0) {
        ret = ckc_target_gate_set_enable(node_id, enable);
    }

    ckc_trace_clock_result("ckc_gate_set_enable", node_id, ret);

    return ret;
}

/**
 * ckc_gate_get_enable() - Tell whether a clock gate is open
 * @node_id: Gate node
 * @enable: true while the clock passes
 *
 * Return: 0 or a negative error code.
 */
int ckc_gate_get_enable(enum ckc_node_id node_id, bool *enable)
{
    int ret;

    if (enable == NULL) {
        ret = -EINVAL;
    } else {
        ret = ckc_target_gate_get_enable(node_id, enable);
    }

    return ret;
}
