/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Clock API of the driver. The resets and the clock masks are in rst.h.
 *
 * Functions returning int give 0 on success or one of these codes:
 *
 *   -EINVAL      bad argument, such as a NULL pointer
 *   -ENOENT      no such node, or the node does not have this control
 *   -ENODEV      the node cannot use this parent
 *   -ERANGE      the value does not fit the register field, or the list is too short
 *   -EPERM       no source or PLL setting gives the rate
 *   -ESRCH       the rate search found no usable source
 *   -ENODATA     the clock has no rate
 *   -EBUSY       the hardware did not take over a value in time
 *   -EIO         a register did not read back as written (CONFIG_MMIO_READBACK)
 *   -EDOM        a PLL divider is outside the datasheet limits
 *   -EOVERFLOW   the PLL or VCO rate is outside the datasheet limits
 *   -EPROTO      the spread spectrum setting is outside the datasheet limits
 *   -ETIMEDOUT   the PLL did not lock
 *   -EOPNOTSUPP  not supported by this chip or node
 */

#ifndef CKC_H
#define CKC_H

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ckc_node.h"
#include "ckc_pll_config.h"

#define CKC_GHZ(ghz) ((int64_t)((ghz) * 1000000000LL))
#define CKC_MHZ(mhz) ((int64_t)((mhz) * 1000000LL))
#define CKC_KHZ(khz) ((int64_t)((khz) * 1000LL))
#define CKC_HZ(hz)   ((int64_t)(hz))

/*
 * Rate flags of ckc_determine_rate() and ckc_set_rate().
 *
 * CKC_RATE_F_AUTO lets the rate search pick any source of the mux that controls the rate.
 * CKC_RATE_F_SRC_CLK(src) fixes that mux to source select src; -ENODEV tells that this source has
 * no usable rate. ckc_parent_to_rate_flags() gives the flags for a parent.
 */
#define CKC_RATE_F_AUTO         0U
#define CKC_RATE_F_SRC_CLK_MASK 0x3FU
#define CKC_RATE_F_FIXED        0x20000000U
#define CKC_RATE_F_SRC_CLK(src) (((uint32_t)(src) & CKC_RATE_F_SRC_CLK_MASK) | CKC_RATE_F_FIXED)
#define CKC_RATE_F_GET_SRC_CLK(flags) ((uint32_t)(flags) & CKC_RATE_F_SRC_CLK_MASK)

struct ckc_rate_request {
    int64_t rate;     /* requested rate in, best rate out */
    int64_t min_rate; /* not used */
    int64_t max_rate; /* not used */
    enum ckc_node_id best_parent_id;
    int64_t best_parent_rate;
};

/*
 * Lock around each register read-modify-write, of clocks and resets alike. It is held for a few
 * instructions only, never nested and never during a delay or a wait. Calls from several cores need
 * a spinlock with interrupts off.
 */
struct ckc_lock_ops {
    void (*lock)(void);
    void (*unlock)(void);
};

void ckc_init(void);
void ckc_set_delay_us_hook(void (*hook)(uint32_t us));
void ckc_set_lock_ops(const struct ckc_lock_ops *ops);

/*
 * A change of a node changes all the clocks behind it: the rate, the source or the divider of a
 * PLL, a mux or a divider. The driver keeps the node itself within its limit, but does not look at
 * the clocks behind it. The caller makes sure that none of them becomes too fast, and slows those
 * down first that would. ckc_get_rate() tells what they run at.
 */
int ckc_determine_rate(enum ckc_node_id node_id, struct ckc_rate_request *request, uint32_t flags);
int ckc_set_rate(enum ckc_node_id node_id, int64_t rate, uint32_t flags);
int ckc_get_rate(enum ckc_node_id node_id, int64_t *rate);
int ckc_parent_to_rate_flags(enum ckc_node_id node_id, enum ckc_node_id parent_id, uint32_t *flags);

int ckc_set_parent(enum ckc_node_id node_id, enum ckc_node_id parent_id);
int ckc_get_parent(enum ckc_node_id node_id, enum ckc_node_id *parent_id);
int ckc_get_possible_parents(enum ckc_node_id node_id, enum ckc_node_id *parent_ids,
                             uint16_t max_parents, uint16_t *num_parents);

int ckc_set_enable(enum ckc_node_id node_id, bool enable);
int ckc_get_enable(enum ckc_node_id node_id, bool *enable);

bool ckc_is_reserved_node(enum ckc_node_id node_id);
#ifdef CONFIG_NODE_NAMES
const char *ckc_get_name(enum ckc_node_id node_id);
#endif

/*
 * On some chips the output of a PLL stops while the PLL is reprogrammed, and the driver does not
 * check whether the PLL is in use. See ckc_node.h of the chip for what the caller must do first.
 *
 * union ckc_pll_config depends on the PLLs of the chip; see its ckc_pll_config.h.
 */
int ckc_pll_set_config(enum ckc_node_id node_id, const union ckc_pll_config *config);
int ckc_pll_get_config(enum ckc_node_id node_id, union ckc_pll_config *config);
int ckc_pll_set_sscg(enum ckc_node_id node_id, uint32_t mod_rate, uint32_t sel_pf);
int ckc_pll_get_min_rate(enum ckc_node_id node_id, int64_t *min_rate);
int ckc_pll_get_max_rate(enum ckc_node_id node_id, int64_t *max_rate);

int ckc_mux_set_value(enum ckc_node_id node_id, uint32_t value);
int ckc_mux_get_value(enum ckc_node_id node_id, uint32_t *value);
int ckc_div_set_value(enum ckc_node_id node_id, uint32_t value);
int ckc_div_get_value(enum ckc_node_id node_id, uint32_t *value);
int ckc_gate_set_enable(enum ckc_node_id node_id, bool enable);
int ckc_gate_get_enable(enum ckc_node_id node_id, bool *enable);

#endif /* CKC_H */
