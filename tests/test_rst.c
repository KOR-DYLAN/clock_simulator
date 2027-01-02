// SPDX-License-Identifier: BSD-3-Clause
/* Reset regression tests, common to every chip. */

#include <stdbool.h>
#include <string.h>

#include "rst.h"
#include "ckc.h"
#include "ckc_mmio.h"
#include "rst_core.h"
#include "rst_node_table.h"
#include "test.h"

/* What a node must do to its register */
struct rst_sample {
    enum rst_node_id id;
    const char *name;
    enum ckc_sfr_block_id block_id;
    uint32_t offset;
    uint32_t bit;
    uint32_t active_level; /* asserts the reset, or stops the clock */
};

/*
 * rst_samples[] of the chip, at least one node of every register block. A chip with clock masks
 * defines RST_HAS_CLOCKS and has rst_clock_samples[] for them as well. RST_SLOW_SAMPLE is the
 * index of a node that takes time to leave its reset, on a chip that has some. RST_KEPT_BLOCK is a
 * block whose reset register does not read back as written, and RST_KEPT_VALUE all resets released.
 * RST_FIRST_SINGLE is the first node that is a bit of its own. The nodes before it stand for
 * several bits, which may be those of other nodes too, and have a test of the chip.
 * RST_HAS_WARM_RESET tells that the chip has warm resets, with a test of their own.
 */
#include "test_rst_samples.h"

#ifndef RST_FIRST_SINGLE
#define RST_FIRST_SINGLE 0
#endif

#define NUM_SAMPLES (sizeof(rst_samples) / sizeof(rst_samples[0]))
#ifdef RST_HAS_CLOCKS
#define NUM_CLOCK_SAMPLES (sizeof(rst_clock_samples) / sizeof(rst_clock_samples[0]))
#endif

/* The two controls of a node; active is a reset that is asserted, or a clock that stands. */
struct control {
    int (*set)(enum rst_node_id node_id, bool active);
    int (*get)(enum rst_node_id node_id, bool *active);
};

static int set_clock_stop(enum rst_node_id node_id, bool active)
{
    return rst_set_clock(node_id, !active);
}

static int get_clock_stop(enum rst_node_id node_id, bool *active)
{
    bool enable;
    int ret = rst_get_clock(node_id, &enable);

    if (!ret) {
        *active = !enable;
    }

    return ret;
}

/* rst_set_state() may take more steps than the change of the bit; see test_states(). */
static const struct control reset_control = { rst_node_set_reset, rst_get_state };
static const struct control clock_control = { set_clock_stop, get_clock_stop };

/* Register the lock hooks look at, and what they saw */
static uintptr_t watch_reg;
static uint32_t watch_locked_val;
static uint32_t watch_unlocked_val;
static int num_locks;
static int num_unlocks;

static void watch_lock(void)
{
    num_locks++;
    if (watch_reg) {
        watch_locked_val = ckc_mmio_read32(watch_reg);
    }
}

static void watch_unlock(void)
{
    num_unlocks++;
    if (watch_reg) {
        watch_unlocked_val = ckc_mmio_read32(watch_reg);
    }
}

static const struct ckc_lock_ops watch_ops = {
    .lock = watch_lock,
    .unlock = watch_unlock,
};

static uintptr_t get_reg(const struct rst_sample *sample)
{
    return ckc_mmio_get_base(sample->block_id) + sample->offset;
}

static bool get_state(enum rst_node_id node_id)
{
    bool asserted = false;

    CHECK_EQ(rst_get_state(node_id, &asserted), 0);

    return asserted;
}

/* One change from a register full of zeros or ones: only the bit of the node may move. */
static void check_change(const struct rst_sample *sample, const struct control *control,
                         uint32_t start, bool active)
{
    uintptr_t reg = get_reg(sample);
    uint32_t mask = 1U << sample->bit;
    bool level = active == (sample->active_level == 1);
    uint32_t expected = level ? start | mask : start & ~mask;
    bool state = !active;

    ckc_mmio_write32(reg, start, 0);
    watch_reg = reg;
    num_locks = 0;
    num_unlocks = 0;

    CHECK_EQ(control->set(sample->id, active), 0);
    CHECK_EQ(ckc_mmio_read32(reg), expected);

    /* the register changes inside the lock, which is taken once */
    CHECK_EQ(num_locks, 1);
    CHECK_EQ(num_unlocks, 1);
    CHECK_EQ(watch_locked_val, start);
    CHECK_EQ(watch_unlocked_val, expected);
    watch_reg = 0;

    CHECK_EQ(control->get(sample->id, &state), 0);
    CHECK_EQ(state, active);
    CHECK_EQ(ckc_mmio_read32(reg), expected);
}

#ifdef RST_KEPT_BLOCK
/* The driver goes by what it wrote, whatever the register reads. */
static void check_kept(const struct rst_sample *sample)
{
    uint32_t mask = 1U << sample->bit;
    uintptr_t reg = get_reg(sample);

    ckc_mmio_write32(reg, 0, 0);
    CHECK_EQ(rst_set_state(sample->id, true), 0);
    CHECK_EQ(ckc_mmio_read32(reg), RST_KEPT_VALUE & ~mask);
    ckc_mmio_write32(reg, mask, 0);
    CHECK_EQ(get_state(sample->id), true);
    CHECK_EQ(rst_set_state(sample->id, false), 0);
    CHECK_EQ(ckc_mmio_read32(reg), RST_KEPT_VALUE);
    ckc_mmio_write32(reg, 0, 0);
    CHECK_EQ(get_state(sample->id), false);
}
#endif

static void check_sample(const struct rst_sample *sample)
{
#ifdef RST_KEPT_BLOCK
    if (sample->block_id == RST_KEPT_BLOCK) {
        check_kept(sample);
        return;
    }
#endif
    check_change(sample, &reset_control, 0, true);
    check_change(sample, &reset_control, 0, false);
    check_change(sample, &reset_control, UINT32_MAX, true);
    check_change(sample, &reset_control, UINT32_MAX, false);
}

static void test_samples(void)
{
    bool has_sample[CKC_NUM_SFR_BLOCKS] = { false };
    uint32_t i;

    for (i = 0; i < NUM_SAMPLES; i++) {
        check_sample(&rst_samples[i]);
#ifdef CONFIG_NODE_NAMES
        CHECK_EQ(strcmp(rst_get_name(rst_samples[i].id), rst_samples[i].name), 0);
#endif
        has_sample[rst_samples[i].block_id] = true;
    }

    /* a new register block needs a sample too */
    for (i = RST_FIRST_SINGLE; i < NUM_RST_NODE; i++) {
        if (rst_node_table[i].reset.block_id < CKC_NUM_SFR_BLOCKS) {
            CHECK_EQ(has_sample[rst_node_table[i].reset.block_id], true);
        }
    }
}

static void test_clock_samples(void)
{
    bool has_sample[CKC_NUM_SFR_BLOCKS] = { false };
    uint32_t i;

#ifdef RST_HAS_CLOCKS
    for (i = 0; i < NUM_CLOCK_SAMPLES; i++) {
        check_change(&rst_clock_samples[i], &clock_control, 0, true);
        check_change(&rst_clock_samples[i], &clock_control, 0, false);
        check_change(&rst_clock_samples[i], &clock_control, UINT32_MAX, true);
        check_change(&rst_clock_samples[i], &clock_control, UINT32_MAX, false);
#ifdef CONFIG_NODE_NAMES
        CHECK_EQ(strcmp(rst_get_name(rst_clock_samples[i].id), rst_clock_samples[i].name), 0);
#endif
        has_sample[rst_clock_samples[i].block_id] = true;
    }
#endif

    for (i = RST_FIRST_SINGLE; i < NUM_RST_NODE; i++) {
        if (rst_node_table[i].clock.block_id < CKC_NUM_SFR_BLOCKS) {
            CHECK_EQ(has_sample[rst_node_table[i].clock.block_id], true);
        }
    }
}

static const struct control *get_control(int index)
{
    return index % 2 ? &clock_control : &reset_control;
}

/* Every control of every node goes to both states, and no other one follows it. */
static void test_nodes_independent(void)
{
    enum { FIRST = 2 * RST_FIRST_SINGLE, NUM_CONTROLS = 2 * NUM_RST_NODE };
    static bool exists[NUM_CONTROLS];
    static bool states[NUM_CONTROLS];
    int num_changed;
    bool active;
    int step;
    int other;
    int i;

    for (i = FIRST; i < NUM_CONTROLS; i++) {
        states[i] = i % 3 == 0;
        exists[i] = get_control(i)->set((enum rst_node_id)(i / 2), states[i]) == 0;
        CHECK_EQ(get_control(i)->get((enum rst_node_id)(i / 2), &active), exists[i] ? 0 : -ENOENT);
    }
    for (i = RST_FIRST_SINGLE; i < NUM_RST_NODE; i++) {
        CHECK_EQ(exists[2 * i] || exists[2 * i + 1], true);
    }

    for (i = FIRST; i < NUM_CONTROLS; i++) {
        for (step = 0; step < 2 && exists[i]; step++) {
            states[i] = !states[i];
            CHECK_EQ(get_control(i)->set((enum rst_node_id)(i / 2), states[i]), 0);

            num_changed = 0;
            for (other = FIRST; other < NUM_CONTROLS; other++) {
                if (exists[other]) {
                    get_control(other)->get((enum rst_node_id)(other / 2), &active);
                    num_changed += active != states[other];
                }
            }
            if (num_changed) {
                printf("node %d: %d controls in the wrong state\n", i / 2, num_changed);
                test_failures++;
            }
        }
    }
}

/* The public function works for every node with a reset, whatever steps the chip needs for it. */
static void test_states(void)
{
    bool asserted;
    int64_t rate;
    int step;
    int ret;
    int i;

    /* some clocks have no valid divider after a reset, and a module does not start without one */
    for (i = 0; i < NUM_CKC_NODE; i++) {
        if (!ckc_get_rate((enum ckc_node_id)i, &rate) && rate == 0) {
            (void)ckc_set_rate((enum ckc_node_id)i, 1000000, 0);
        }
    }

    for (i = 0; i < NUM_RST_NODE; i++) {
        ret = rst_get_state((enum rst_node_id)i, &asserted);
        for (step = 0; step < 4; step++) {
            CHECK_EQ(rst_set_state((enum rst_node_id)i, step < 2), ret);
            if (!ret) {
                CHECK_EQ(get_state((enum rst_node_id)i), step < 2);
            }
        }
    }
}

static void test_bad_arguments(void)
{
    static const enum rst_node_id bad_ids[] = { RST_INVALID_NODE_ID, NUM_RST_NODE };
    bool asserted;
    uint32_t i;

    num_locks = 0;

    for (i = 0; i < sizeof(bad_ids) / sizeof(bad_ids[0]); i++) {
        CHECK_EQ(rst_set_state(bad_ids[i], true), -ENOENT);
        CHECK_EQ(rst_set_state(bad_ids[i], false), -ENOENT);

        /* the output stays as it is */
        asserted = true;
        CHECK_EQ(rst_get_state(bad_ids[i], &asserted), -ENOENT);
        CHECK_EQ(asserted, true);
        asserted = false;
        CHECK_EQ(rst_get_state(bad_ids[i], &asserted), -ENOENT);
        CHECK_EQ(asserted, false);
        CHECK_EQ(rst_set_clock(bad_ids[i], true), -ENOENT);
        CHECK_EQ(rst_get_clock(bad_ids[i], &asserted), -ENOENT);
        CHECK_EQ(asserted, false);
#ifdef CONFIG_NODE_NAMES
        CHECK_EQ(rst_get_name(bad_ids[i]) == NULL, 1);
#endif
    }

    CHECK_EQ(rst_get_state(rst_samples[0].id, NULL), -EINVAL);
    CHECK_EQ(rst_get_clock(rst_samples[0].id, NULL), -EINVAL);

    /* nothing was written */
    CHECK_EQ(num_locks, 0);
}

#ifndef RST_HAS_WARM_RESET
static void test_no_warm_reset(void)
{
    int id;

    num_locks = 0;
    for (id = -1; id <= NUM_RST_WARM_RESET; id++) {
        CHECK_EQ(rst_run_warm_reset((enum rst_warm_reset_id)id), -EOPNOTSUPP);
    }
    CHECK_EQ(num_locks, 0);
}
#endif

#ifdef RST_SLOW_SAMPLE
static const struct rst_sample *stuck_sample;

/* The block goes back into its reset once the lock is free: it does not get ready. */
static void stuck_unlock(void)
{
    uintptr_t reg = get_reg(stuck_sample);

    ckc_mmio_write32(reg, ckc_mmio_read32(reg) | 1U << stuck_sample->bit, 0);
}

static const struct ckc_lock_ops stuck_ops = {
    .lock = watch_lock,
    .unlock = stuck_unlock,
};

/* The wait for a release ends, and only nodes that need one wait. */
static void test_slow_release(void)
{
    ckc_set_lock_ops(&stuck_ops);

    stuck_sample = &rst_samples[RST_SLOW_SAMPLE];
    CHECK_EQ(rst_set_state(stuck_sample->id, false), -EBUSY);
    CHECK_EQ(rst_set_state(stuck_sample->id, true), 0);

    stuck_sample = &rst_samples[0];
    CHECK_EQ(rst_set_state(stuck_sample->id, false), 0);

    ckc_set_lock_ops(&watch_ops);
}
#endif

int main(void)
{
    ckc_init();
    ckc_set_lock_ops(&watch_ops);

    test_states();
    test_samples();
    test_clock_samples();
    test_nodes_independent();
    test_bad_arguments();
#ifndef RST_HAS_WARM_RESET
    test_no_warm_reset();
#endif
#ifdef RST_SLOW_SAMPLE
    test_slow_release();
#endif

    /* the lock is optional */
    ckc_set_lock_ops(NULL);
    CHECK_EQ(rst_set_state(rst_samples[0].id, true), 0);
    CHECK_EQ(get_state(rst_samples[0].id), true);

    return test_result();
}
