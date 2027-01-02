/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Clock API of the driver. The resets and the clock masks are in rst.h.
 *
 * Functions returning int give 0 on success or one of these codes:
 *
 *   -EINVAL      bad argument, such as a NULL pointer
 *   -ENOENT      no such node, Q-channel or monitor, or the node does not have this control
 *   -ENODEV      the node cannot use this parent
 *   -ERANGE      the value does not fit the register field, or the list is too short
 *   -EPERM       no source or PLL setting gives the rate
 *   -EACCES      the registers belong to another processor, or their write protection does not
 *                open; the driver opens it before a change, and leaves it open
 *   -ESRCH       the rate search found no usable source
 *   -ENODATA     the clock has no rate, or the monitor does not work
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

#include "ckc_monitor_id.h"
#include "ckc_node.h"
#include "ckc_pll_config.h"
#include "ckc_qch_id.h"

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
 *
 * CKC_RATE_F_EVEN_DIV, together with either of them, is for a clock that must be high for half of
 * its cycle. Most dividers reach that only with an even divisor, so the search leaves out the odd
 * ones; 1 is fine when the source is such a clock itself. The rate may be lower than without the
 * flag. The driver does not remember the flag, and ckc_set_parent(), ckc_mux_set_value() and
 * ckc_div_set_value() do not know it. It changes nothing for a PLL or an oscillator.
 */
#define CKC_RATE_F_AUTO         0U
#define CKC_RATE_F_SRC_CLK_MASK 0x3FU
#define CKC_RATE_F_FIXED        0x20000000U
#define CKC_RATE_F_EVEN_DIV     0x40000000U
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
 * instructions only, and for the hook of the trace if there is one, never nested and never during a
 * delay or a wait. Calls from several cores need a spinlock with interrupts off.
 */
struct ckc_lock_ops {
    void (*lock)(void);
    void (*unlock)(void);
};

void ckc_init(void);
void ckc_set_delay_us_hook(void (*hook)(uint32_t us));
void ckc_set_lock_ops(const struct ckc_lock_ops *ops);

#ifdef CONFIG_TRACE
/*
 * Trace: what was asked for, each register that changes, and how it ended. A wrong setting can hang
 * the chip, so the text comes in pieces: what is about to happen is out before it happens, and the
 * last text tells where the chip stands.
 *
 *   ckc_set_rate(uart0, rate=48000000, flags=0x00000000)
 *     write 0x10000100: 0x00000001 -> 0x80000003 ... done, reads 0x80000003
 *     wait  0x10000100 & 0x40000000 == 0x00000000 ... done
 *   ckc_set_rate: ok
 *     rate  48000000 Hz
 *
 * Functions that only tell something are left out. A "\n" ends a line. The value in front of the
 * arrow is there when the driver has read it. With the bus buffering writes, a write may show
 * "done" and hang the next access; CKC_TRACE_F_READBACK tells them apart.
 *
 * The hook has to put the text out before it returns, for example to a UART that it polls: what is
 * in a buffer is lost when the chip hangs. It is also called with the lock of ckc_set_lock_ops()
 * held, so it must not take that lock, sleep, or call the driver. Two calls at the same time mix
 * their lines. The output makes every step slower.
 */
#define CKC_TRACE_F_READ     0x1U /* show each register that is read, too */
#define CKC_TRACE_F_READBACK 0x2U /* read each register after the write, and the rate at the end */

void ckc_set_trace_hook(void (*hook)(const char *text), uint32_t flags);
#endif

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

/*
 * Automatic gating: the hardware stops a clock while nothing needs it. It saves power only; a clock
 * that is gated has the same rate. -EOPNOTSUPP tells that the chip or the clock does not have it.
 *
 * ckc_set_auto_gate() is for a gate, a mux or a divider. All the blocks behind it have to ask for
 * the clock in hardware: one that cannot ask loses it. ckc_set_enable() goes back to switching by
 * hand.
 */
int ckc_set_auto_gate(enum ckc_node_id node_id, bool enable);
int ckc_get_auto_gate(enum ckc_node_id node_id, bool *enable);

/*
 * A Q-channel, by its id in ckc_qch_id.h of the chip, is a clock controller that asks one block
 * whether its clock may stop, and waits for the answer. Such a clock is mostly no node.
 *
 * -EBUSY: the controller has not taken the mode yet, or the block needs its clock, which runs on.
 */
enum ckc_qch_mode {
    CKC_QCH_RUN,  /* the clock always runs */
    CKC_QCH_AUTO, /* the hardware stops it while the block is idle */
    CKC_QCH_STOP, /* the clock stands, once the block has agreed */
};

/**
 * struct ckc_qch_status - Signals of a Q-channel
 * @active: The block needs the clock, or is going to
 * @accepted: The clock runs; false: the block has agreed to a stop
 * @denied: The block has refused the last request to stop
 * @fault: An answer broke the rules of the Q-channel; always false on a chip that does not tell
 */
struct ckc_qch_status {
    bool active;
    bool accepted;
    bool denied;
    bool fault;
};

int ckc_qch_set_mode(enum ckc_qch_id qch_id, enum ckc_qch_mode mode);
int ckc_qch_get_mode(enum ckc_qch_id qch_id, enum ckc_qch_mode *mode);

/* Cycles that a block must have been idle before its clock stops in CKC_QCH_AUTO */
int ckc_qch_set_delay(enum ckc_qch_id qch_id, uint32_t cycles);
int ckc_qch_get_delay(enum ckc_qch_id qch_id, uint32_t *cycles);

int ckc_qch_get_status(enum ckc_qch_id qch_id, struct ckc_qch_status *status);

/*
 * Clock monitors: hardware that counts a clock against the crystal, and reports one that is too
 * fast, too slow or dead to the fault management of the chip. What happens then is up to the fault
 * management, which the driver does not touch. The ids are in ckc_monitor_id.h of the chip; without
 * monitors, and for what a monitor cannot tell, the functions give -EOPNOTSUPP.
 *
 * A monitor does not know what the clock is set to. Stop it before the clock changes, and start it
 * with the new rate after that; ckc_get_rate() tells the rate. The tolerance is in millionths, and
 * includes the spread of a PLL with spread spectrum and the error of the crystal. -ERANGE: the
 * counters cannot tell such a small deviation at this rate.
 */
#define CKC_MONITOR_PERCENT(percent) ((uint32_t)((percent) * 10000))
#define CKC_MONITOR_MAX_TOLERANCE    500000U

/**
 * struct ckc_monitor_status - What a monitor has seen since its start
 * @running: The monitor works; the others are of no use while it does not
 * @out_of_range: The clock has been too fast or too slow
 * @too_fast: It has been too fast; always false for a monitor that only tells @out_of_range
 * @too_slow: It has been too slow; the same
 * @stopped: The clock has stopped, or never ran
 */
struct ckc_monitor_status {
    bool running;
    bool out_of_range;
    bool too_fast;
    bool too_slow;
    bool stopped;
};

int ckc_monitor_start(enum ckc_monitor_id monitor_id, int64_t rate, uint32_t tolerance);
int ckc_monitor_stop(enum ckc_monitor_id monitor_id);
int ckc_monitor_get_status(enum ckc_monitor_id monitor_id, struct ckc_monitor_status *status);

/*
 * Measures the clock of a monitor that works. -ENODATA: it does not work. -EOPNOTSUPP: it only
 * compares, and cannot measure. With an error the rate stays as it is.
 */
int ckc_monitor_get_rate(enum ckc_monitor_id monitor_id, int64_t *rate);

#endif /* CKC_H */
