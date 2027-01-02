// SPDX-License-Identifier: BSD-3-Clause
/*
 * Trace of calls and registers, for every clock and module of the chip.
 *
 * The linker sends each bus access through the functions here. At that moment the trace must have
 * told of it already: on a board it may be the last thing that happens.
 */

#include <inttypes.h>
#include <stdbool.h>
#include <string.h>

#include "ckc.h"
#include "ckc_sim.h"
#include "rst.h"
#include "test.h"

#define LINE_MAX_LEN   400U
#define MAX_NESTING    8
#define MAX_COMPLAINTS 10

uint32_t __real_ckc_mmio_bus_read32(uintptr_t addr);
void __real_ckc_mmio_bus_write32(uintptr_t addr, uint32_t val);
uint32_t __wrap_ckc_mmio_bus_read32(uintptr_t addr);
void __wrap_ckc_mmio_bus_write32(uintptr_t addr, uint32_t val);
uintptr_t ckc_sim_get_bus_addr(uintptr_t addr);

static char line[LINE_MAX_LEN];
static char calls[MAX_NESTING][64];
static int num_calls;
static int complaints;

static bool tracing;
static uint32_t trace_flags;
static bool lock_held;

/* What the trace told, and what the bus saw */
static uint32_t lines;
static uint32_t told_writes;
static uint32_t told_reads;
static uint32_t told_results;
static uint32_t told_rates;
static uint32_t told_readbacks;
static uint32_t told_timeouts;
static uint32_t told_delays;
static uint32_t told_old_values;
static uint32_t bus_writes;
static uint32_t bus_reads;

/* A sum over all accesses in their order */
static uint64_t access_sum;

static void complain(const char *what)
{
    if (complaints++ < MAX_COMPLAINTS) {
        printf("%s: '%s'\n", what, line);
    }
    test_failures++;
}

static bool starts_with(const char *text, const char *start)
{
    return !strncmp(text, start, strlen(start));
}

static bool ends_with(const char *text, const char *end)
{
    size_t len = strlen(text);

    return len >= strlen(end) && !strcmp(&text[len - strlen(end)], end);
}

/* A call ends with the line "<function>: <result>", after the calls in it. */
static void check_call(void)
{
    char *colon = strstr(line, ": ");
    char *paren = strchr(line, '(');

    if (paren && (!colon || paren < colon)) {
        *paren = '\0';
        if (num_calls < MAX_NESTING) {
            snprintf(calls[num_calls], sizeof(calls[0]), "%.63s", line);
        }
        num_calls++;
        *paren = '(';
        if (!ends_with(line, ")")) {
            complain("call without an end");
        }
    } else if (colon && num_calls > 0) {
        num_calls--;
        *colon = '\0';
        if (strcmp(line, calls[num_calls])) {
            complain("result of another call");
        }
        *colon = ':';
        if (strcmp(colon, ": ok") && !starts_with(colon, ": -E")) {
            complain("unknown result");
        }
        told_results++;
    } else {
        complain("unknown line");
    }
}

static void check_line(void)
{
    lines++;
    if (starts_with(line, "  write ")) {
        told_writes++;
        told_old_values += strstr(line, " -> ") != NULL;
        told_readbacks += strstr(line, "done, reads 0x") != NULL;
        if (!strstr(line, " ... done")) {
            complain("write without an end");
        }
#ifndef CONFIG_MMIO_READBACK
        if (!(trace_flags & CKC_TRACE_F_READBACK) && !ends_with(line, " ... done")) {
            complain("write with a further access");
        }
#endif
    } else if (starts_with(line, "  read  ")) {
        told_reads++;
    } else if (starts_with(line, "  wait  ")) {
        told_timeouts += strstr(line, " ... timeout, reads 0x") != NULL;
        if (!ends_with(line, " ... done") && !strstr(line, " ... timeout, reads 0x")) {
            complain("wait without an end");
        }
    } else if (starts_with(line, "  delay ")) {
        told_delays++;
        if (!ends_with(line, " us ... done")) {
            complain("delay without an end");
        }
    } else if (starts_with(line, "  rate  ")) {
        told_rates++;
        if (!ends_with(line, " Hz")) {
            complain("rate without a unit");
        }
    } else {
        check_call();
    }
}

static void trace(const char *text)
{
    size_t len = strlen(line);

    if (!tracing) {
        complain("text after the end of the trace");
    }
    if (len + strlen(text) >= sizeof(line)) {
        complain("long line");
        len = 0;
    }
    strcpy(&line[len], text);
    if (ends_with(line, "\n")) {
        line[strlen(line) - 1] = '\0';
        if (strchr(line, '\n')) {
            complain("two lines at once");
        }
        check_line();
        line[0] = '\0';
    }
}

static void add_access(uintptr_t addr, uint32_t val, bool write)
{
    access_sum = (access_sum * 1099511628211U) ^ ckc_sim_get_bus_addr(addr);
    access_sum = (access_sum * 1099511628211U) ^ (((uint64_t)val << 1) | write);
}

uint32_t __wrap_ckc_mmio_bus_read32(uintptr_t addr)
{
    char expected[64];
    uint32_t val;

    if (tracing && (trace_flags & CKC_TRACE_F_READ)) {
        snprintf(expected, sizeof(expected), "  read  0x%08" PRIxPTR " ... ",
                 ckc_sim_get_bus_addr(addr));
        /* the other accesses belong to a write or to a wait, which are out already */
        if (!strcmp(line, expected)) {
            bus_reads++;
        } else if (!(starts_with(line, "  write ") && ends_with(line, "done, reads ")) &&
                   !(starts_with(line, "  wait  ") && ends_with(line, " ... "))) {
            complain("read that nobody told");
        }
    }

    val = __real_ckc_mmio_bus_read32(addr);
    add_access(addr, val, false);

    return val;
}

void __wrap_ckc_mmio_bus_write32(uintptr_t addr, uint32_t val)
{
    char start[64];
    char end[64];

    if (tracing) {
        bus_writes++;
        snprintf(start, sizeof(start), "  write 0x%08" PRIxPTR ": ", ckc_sim_get_bus_addr(addr));
        snprintf(end, sizeof(end), " 0x%08" PRIx32 " ... ", val);
        if (!starts_with(line, start) || !ends_with(line, end)) {
            complain("write that nobody told");
        }
    }

    __real_ckc_mmio_bus_write32(addr, val);
    add_access(addr, val, true);
}

static void delay(uint32_t us)
{
    char expected[64];

    snprintf(expected, sizeof(expected), "  delay %" PRIu32 " us ... ", us);
    if (tracing && strcmp(line, expected)) {
        complain("delay that nobody told");
    }
}

static void lock(void)
{
    CHECK_EQ(lock_held, false);
    lock_held = true;
}

static void unlock(void)
{
    CHECK_EQ(lock_held, true);
    lock_held = false;
}

static void start(bool enable, uint32_t flags)
{
    ckc_sim_reset();
    tracing = enable;
    trace_flags = flags;
    line[0] = '\0';
    num_calls = 0;
    lines = told_writes = told_reads = told_results = told_rates = told_timeouts = 0;
    told_delays = told_old_values = told_readbacks = bus_writes = bus_reads = 0;
    access_sum = 0;
    ckc_set_trace_hook(enable ? trace : NULL, flags);
}

static void stop(void)
{
    CHECK_EQ(strlen(line), 0);
    CHECK_EQ(num_calls, 0);
    CHECK_EQ(told_writes, bus_writes);
    CHECK_EQ(told_reads, bus_reads);
    ckc_set_trace_hook(NULL, 0);
    tracing = false;
}

/* Every function that changes something, at every node. Returns the number of calls. */
static uint32_t run_all(void)
{
    enum ckc_node_id node_id;
    enum ckc_node_id parent_id;
    union ckc_pll_config config;
    int64_t rate;
    uint32_t value;
    uint32_t count = 1;
    int i;

    ckc_init();
    for (i = 0; i < NUM_CKC_NODE; i++) {
        node_id = (enum ckc_node_id)i;
        rate = 0;
        (void)ckc_get_rate(node_id, &rate);
        (void)ckc_set_enable(node_id, true);
        (void)ckc_set_rate(node_id, rate / 2, CKC_RATE_F_AUTO);
        (void)ckc_set_rate(node_id, -1, CKC_RATE_F_AUTO);
        (void)ckc_set_enable(node_id, false);
        (void)ckc_gate_set_enable(node_id, true);
        (void)ckc_pll_set_sscg(node_id, 1000, 0);
        count += 6;
        if (!ckc_get_parent(node_id, &parent_id)) {
            (void)ckc_set_parent(node_id, parent_id);
            count++;
        }
        if (!ckc_mux_get_value(node_id, &value)) {
            (void)ckc_mux_set_value(node_id, value);
            count++;
        }
        if (!ckc_div_get_value(node_id, &value)) {
            (void)ckc_div_set_value(node_id, value);
            count++;
        }
        if (!ckc_pll_get_config(node_id, &config)) {
            (void)ckc_pll_set_config(node_id, &config);
            count++;
        }
        (void)ckc_set_auto_gate(node_id, false);
    }
    for (i = 0; i < NUM_RST_NODE; i++) {
        (void)rst_set_state((enum rst_node_id)i, true);
        (void)rst_set_state((enum rst_node_id)i, false);
        (void)rst_set_clock((enum rst_node_id)i, true);
        count += 3;
    }
    for (i = -1; i < 4; i++) {
        (void)ckc_qch_set_mode((enum ckc_qch_id)i, CKC_QCH_RUN);
        (void)ckc_qch_set_delay((enum ckc_qch_id)i, 1);
        (void)ckc_monitor_start((enum ckc_monitor_id)i, 1, 0);
        (void)ckc_monitor_stop((enum ckc_monitor_id)i);
        count += 4;
    }
    for (i = 0; i < NUM_RST_WARM_RESET; i++) {
        (void)rst_run_warm_reset((enum rst_warm_reset_id)i);
        count++;
    }

    return count + NUM_CKC_NODE;
}

static void test_all(void)
{
    uint64_t sum;
    uint32_t count;

    start(false, 0);
    (void)run_all();
    sum = access_sum;
    CHECK_EQ(lines, 0);

    /* the bus sees the same accesses while the trace runs */
    start(true, 0);
    count = run_all();
    stop();
    CHECK_EQ(access_sum == sum, true);
    CHECK_EQ(told_results >= count, true);
    CHECK_EQ(told_writes > 0, true);
    CHECK_EQ(told_old_values > 0, true);
    CHECK_EQ(told_reads, 0);
    CHECK_EQ(told_rates, 0);
    printf("%u calls, %u writes, %u with the old value, %u delays\n", (unsigned)told_results,
           (unsigned)told_writes, (unsigned)told_old_values, (unsigned)told_delays);

    start(true, CKC_TRACE_F_READ);
    (void)run_all();
    stop();
    CHECK_EQ(access_sum == sum, true);
    CHECK_EQ(told_reads > 0, true);

    start(true, CKC_TRACE_F_READ | CKC_TRACE_F_READBACK);
    (void)run_all();
    stop();
    CHECK_EQ(told_rates > 0, true);
    CHECK_EQ(told_readbacks > 0, true);
}

static char text[1000];

static void collect(const char *piece)
{
    if (strlen(text) + strlen(piece) < sizeof(text)) {
        strcat(text, piece);
    }
}

static void test_text(void)
{
    char expected[200];

    ckc_sim_reset();
    text[0] = '\0';
    ckc_set_trace_hook(collect, 0);

    /* unknown nodes have no name, and the smallest number has its digits */
    CHECK_EQ(ckc_set_rate(NUM_CKC_NODE, INT64_MIN, 0xABCU), -ERANGE);
    snprintf(expected, sizeof(expected),
             "ckc_set_rate(%d, rate=-9223372036854775808, flags=0x00000abc)\n"
             "ckc_set_rate: -ERANGE\n",
             (int)NUM_CKC_NODE);
    CHECK_EQ(strcmp(text, expected), 0);

    text[0] = '\0';
    CHECK_EQ(rst_set_clock(RST_INVALID_NODE_ID, true), -ENOENT);
    CHECK_EQ(strcmp(text, "rst_set_clock(-1, enable=true)\nrst_set_clock: -ENOENT\n"), 0);

    /* functions that only tell something are silent */
    text[0] = '\0';
    (void)ckc_get_rate((enum ckc_node_id)0, &(int64_t){ 0 });
    CHECK_EQ(strlen(text), 0);

    ckc_set_trace_hook(NULL, 0);
    (void)ckc_set_enable((enum ckc_node_id)0, true);
    CHECK_EQ(strlen(text), 0);
}

static bool time_out(uintptr_t addr, uint32_t mask, uint32_t expected)
{
    (void)addr;
    (void)mask;
    (void)expected;

    return true;
}

static void test_timeout(void)
{
    start(true, 0);
    ckc_sim_set_timeout_hook(time_out);
    (void)run_all();
    ckc_sim_set_timeout_hook(NULL);
    stop();
    CHECK_EQ(told_timeouts > 0, true);
}

int main(void)
{
    static const struct ckc_lock_ops lock_ops = { .lock = lock, .unlock = unlock };

    ckc_set_delay_us_hook(delay);
    ckc_set_lock_ops(&lock_ops);

    test_all();
    test_text();
    test_timeout();

    return test_result();
}
