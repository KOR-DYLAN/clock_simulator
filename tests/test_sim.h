/* SPDX-License-Identifier: BSD-3-Clause */
/* Common parts of the tests against a register model that checks the rules of the chip. */

#ifndef TEST_SIM_H
#define TEST_SIM_H

#include "ckc.h"
#include "ckc_sim.h"
#include "test.h"

/* The test of a chip defines it as the largest step of its PLLs in Hz. */
#ifndef TEST_RATE_STEP
#error "TEST_RATE_STEP must be defined before test_sim.h"
#endif

/* The step before must not have broken a rule of the data sheet. */
#define CHECK_NO_FAULT() test_check_no_fault(__FILE__, __LINE__)

/* The call succeeds, and by the rules of the data sheet */
#define CHECK_OK(call) \
    do { \
        CHECK_EQ(call, 0); \
        CHECK_NO_FAULT(); \
    } while (0)

static inline void test_check_no_fault(const char *file, int line)
{
    const char *fault = ckc_sim_take_fault();

    if (fault) {
        printf("%s:%d: %s\n", file, line, fault);
        test_failures++;
    }
}

static inline int64_t get_rate(enum ckc_node_id node_id)
{
    int64_t rate = -1;

    CHECK_EQ(ckc_get_rate(node_id, &rate), 0);

    return rate;
}

static inline uint32_t get_mux(enum ckc_node_id node_id)
{
    uint32_t sel = UINT32_MAX;

    CHECK_EQ(ckc_mux_get_value(node_id, &sel), 0);

    return sel;
}

/* Divisor; the driver counts from 0 */
static inline uint32_t get_div(enum ckc_node_id node_id)
{
    uint32_t div = UINT32_MAX;

    CHECK_EQ(ckc_div_get_value(node_id, &div), 0);

    return div + 1;
}

static inline bool is_enabled(enum ckc_node_id node_id)
{
    bool enable = false;

    CHECK_EQ(ckc_get_enable(node_id, &enable), 0);

    return enable;
}

/* The fraction of a PLL has steps; the rate is never too high. */
#define CHECK_RATE(node_id, expected) \
    test_check_rate(__FILE__, __LINE__, #node_id, get_rate(node_id), expected)

static inline void test_check_rate(const char *file, int line, const char *node, int64_t actual,
                                   int64_t expected)
{
    if (actual > expected || actual < expected - TEST_RATE_STEP) {
        printf("%s:%d: %s runs at %lld, expected %lld\n", file, line, node, (long long)actual,
               (long long)expected);
        test_failures++;
    }
}

static inline void start_pll(enum ckc_node_id pll, int64_t rate)
{
    CHECK_OK(ckc_set_rate(pll, rate, 0));
    CHECK_OK(ckc_set_enable(pll, true));
    CHECK_RATE(pll, rate);
}

#endif /* TEST_SIM_H */
