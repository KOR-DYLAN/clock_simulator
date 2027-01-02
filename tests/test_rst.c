// SPDX-License-Identifier: BSD-3-Clause
/* Reset regression tests, common to every chip. */

#include <stdbool.h>
#include <string.h>

#include "rst.h"
#include "ckc.h"
#include "ckc_mmio.h"
#include "rst_node_table.h"
#include "test.h"

/* What a node must do to its register */
struct rst_sample {
    enum rst_node_id id;
    const char *name;
    enum ckc_sfr_block_id block_id;
    uint32_t offset;
    uint32_t bit;
    uint32_t assert_level;
};

/*
 * rst_samples[] of the chip, at least one node of every register block. RST_SLOW_SAMPLE is the
 * index of a node that takes time to leave its reset, on a chip that has some. RST_KEPT_BLOCK is a
 * block whose reset register does not read back as written, and RST_KEPT_VALUE all resets released.
 */
#include "test_rst_samples.h"

#define NUM_SAMPLES (sizeof(rst_samples) / sizeof(rst_samples[0]))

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
static void check_change(const struct rst_sample *sample, uint32_t start, bool assert_reset)
{
    uintptr_t reg = get_reg(sample);
    uint32_t mask = 1U << sample->bit;
    bool level = assert_reset == (sample->assert_level == 1);
    uint32_t expected = level ? start | mask : start & ~mask;

    ckc_mmio_write32(reg, start, 0);
    watch_reg = reg;
    num_locks = 0;
    num_unlocks = 0;

    CHECK_EQ(rst_set_state(sample->id, assert_reset), 0);
    CHECK_EQ(ckc_mmio_read32(reg), expected);

    /* the register changes inside the lock, which is taken once */
    CHECK_EQ(num_locks, 1);
    CHECK_EQ(num_unlocks, 1);
    CHECK_EQ(watch_locked_val, start);
    CHECK_EQ(watch_unlocked_val, expected);
    watch_reg = 0;

    CHECK_EQ(get_state(sample->id), assert_reset);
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
    check_change(sample, 0, true);
    check_change(sample, 0, false);
    check_change(sample, UINT32_MAX, true);
    check_change(sample, UINT32_MAX, false);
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
    for (i = 0; i < NUM_RST_NODE; i++) {
        CHECK_EQ(has_sample[rst_node_table[i].block_id], true);
    }
}

/* Every node goes to both states, and no other node follows it. */
static void test_nodes_independent(void)
{
    static bool states[NUM_RST_NODE];
    int num_changed;
    int step;
    int other;
    int id;

    for (id = 0; id < NUM_RST_NODE; id++) {
        CHECK_EQ(rst_set_state((enum rst_node_id)id, id % 3 == 0), 0);
        states[id] = id % 3 == 0;
    }

    for (id = 0; id < NUM_RST_NODE; id++) {
        for (step = 0; step < 2; step++) {
            states[id] = !states[id];
            CHECK_EQ(rst_set_state((enum rst_node_id)id, states[id]), 0);

            num_changed = 0;
            for (other = 0; other < NUM_RST_NODE; other++) {
                num_changed += get_state((enum rst_node_id)other) != states[other];
            }
            if (num_changed) {
                printf("node %d: %d nodes in the wrong state\n", id, num_changed);
                test_failures++;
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
#ifdef CONFIG_NODE_NAMES
        CHECK_EQ(rst_get_name(bad_ids[i]) == NULL, 1);
#endif
    }

    CHECK_EQ(rst_get_state(rst_samples[0].id, NULL), -EINVAL);

    /* nothing was written */
    CHECK_EQ(num_locks, 0);
}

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
    ckc_set_lock_ops(&watch_ops);

    test_samples();
    test_nodes_independent();
    test_bad_arguments();
#ifdef RST_SLOW_SAMPLE
    test_slow_release();
#endif

    /* the lock is optional */
    ckc_set_lock_ops(NULL);
    CHECK_EQ(rst_set_state(rst_samples[0].id, true), 0);
    CHECK_EQ(get_state(rst_samples[0].id), true);

    return test_result();
}
