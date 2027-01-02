// SPDX-License-Identifier: BSD-3-Clause
/* Text of the trace. Empty without CONFIG_TRACE. */

#include "ckc_trace.h"
#include "ckc_trace_bus.h"

#ifdef CONFIG_TRACE
#include "ckc.h"
#include "ckc_target.h"
#include "rst.h"

/* Digits of a 64-bit number, the sign and the end of the text */
#define CKC_TRACE_NUM_LEN 21U

/* Registers and masks always have as many digits */
#define CKC_TRACE_HEX_DIGITS 8U

/* A build whose registers are not at the address of the data sheet, such as a simulation */
#ifdef CONFIG_TRACE_ADDR
uintptr_t CONFIG_TRACE_ADDR(uintptr_t addr);
#endif

struct ckc_trace_error {
    int code;
    const char *name;
};

static void (*ckc_trace_hook)(const char *text);
static uint32_t ckc_trace_flags;

/* The last read, which tells the old value when a write to the same register follows */
static uintptr_t ckc_trace_last_addr;
static uint32_t ckc_trace_last_val;
static bool ckc_trace_last_valid;

/**
 * ckc_set_trace_hook() - Register the output of the trace
 * @hook: Puts out a piece of text before it returns, or NULL for no trace
 * @flags: CKC_TRACE_F_*
 *
 * It may be called before ckc_init(). See ckc.h for what the hook may do.
 */
void ckc_set_trace_hook(void (*hook)(const char *text), uint32_t flags)
{
    ckc_trace_hook = hook;
    ckc_trace_flags = flags;
    ckc_trace_last_valid = false;
}

static void ckc_trace_text(const char *text)
{
    if (ckc_trace_hook != NULL) {
        ckc_trace_hook(text);
    }
}

static void ckc_trace_put_dec(int64_t val)
{
    char text[CKC_TRACE_NUM_LEN];
    uint32_t pos = CKC_TRACE_NUM_LEN - 1U;
    uint64_t rest = (val < 0) ? ((uint64_t)0U - (uint64_t)val) : (uint64_t)val;

    text[pos] = '\0';
    do {
        pos--;
        text[pos] = "0123456789"[rest % 10U];
        rest /= 10U;
    } while (rest != 0U);
    if (val < 0) {
        pos--;
        text[pos] = '-';
    }

    ckc_trace_text(&text[pos]);
}

static void ckc_trace_put_hex(uint64_t val)
{
    char text[CKC_TRACE_NUM_LEN];
    uint32_t pos = CKC_TRACE_NUM_LEN - 1U;
    uint32_t digits = 0U;
    uint64_t rest = val;

    text[pos] = '\0';
    while ((digits < CKC_TRACE_HEX_DIGITS) || (rest != 0U)) {
        pos--;
        text[pos] = "0123456789abcdef"[rest % 16U];
        rest /= 16U;
        digits++;
    }

    ckc_trace_text("0x");
    ckc_trace_text(&text[pos]);
}

static void ckc_trace_put_addr(uintptr_t addr)
{
#ifdef CONFIG_TRACE_ADDR
    ckc_trace_put_hex(CONFIG_TRACE_ADDR(addr));
#else
    ckc_trace_put_hex(addr);
#endif
}

static void ckc_trace_put_name(const char *name, int64_t id)
{
    if (name != NULL) {
        ckc_trace_text(name);
    } else {
        ckc_trace_put_dec(id);
    }
}

static void ckc_trace_put_clock(enum ckc_node_id node_id)
{
#ifdef CONFIG_NODE_NAMES
    ckc_trace_put_name(ckc_get_name(node_id), (int64_t)node_id);
#else
    ckc_trace_put_name(NULL, (int64_t)node_id);
#endif
}

static void ckc_trace_put_error(int code)
{
    static const struct ckc_trace_error errors[] = {
        { -EACCES, "-EACCES" },
        { -EBUSY, "-EBUSY" },
        { -EDOM, "-EDOM" },
        { -EINVAL, "-EINVAL" },
        { -EIO, "-EIO" },
        { -ENODATA, "-ENODATA" },
        { -ENODEV, "-ENODEV" },
        { -ENOENT, "-ENOENT" },
        { -EOPNOTSUPP, "-EOPNOTSUPP" },
        { -EOVERFLOW, "-EOVERFLOW" },
        { -EPERM, "-EPERM" },
        { -EPROTO, "-EPROTO" },
        { -ERANGE, "-ERANGE" },
        { -ESRCH, "-ESRCH" },
        { -ETIMEDOUT, "-ETIMEDOUT" },
    };
    const char *name = NULL;
    uint32_t i;

    for (i = 0U; i < (uint32_t)(sizeof(errors) / sizeof(errors[0])); i++) {
        if (errors[i].code == code) {
            name = errors[i].name;
        }
    }

    ckc_trace_put_name(name, (int64_t)code);
}

/* Calls */

/* An argument after the first one */
static void ckc_trace_put_arg(const char *name)
{
    ckc_trace_text(", ");
    ckc_trace_text(name);
    ckc_trace_text("=");
}

void ckc_trace_call(const char *func)
{
    ckc_trace_text(func);
    ckc_trace_text("(");
}

void ckc_trace_id(const char *func, int64_t id)
{
    ckc_trace_call(func);
    ckc_trace_put_dec(id);
}

void ckc_trace_clock(const char *func, enum ckc_node_id node_id)
{
    ckc_trace_call(func);
    ckc_trace_put_clock(node_id);
}

void ckc_trace_module(const char *func, enum rst_node_id node_id)
{
    ckc_trace_call(func);
#ifdef CONFIG_NODE_NAMES
    ckc_trace_put_name(rst_get_name(node_id), (int64_t)node_id);
#else
    ckc_trace_put_name(NULL, (int64_t)node_id);
#endif
}

void ckc_trace_dec(const char *name, int64_t val)
{
    ckc_trace_put_arg(name);
    ckc_trace_put_dec(val);
}

void ckc_trace_hex(const char *name, uint32_t val)
{
    ckc_trace_put_arg(name);
    ckc_trace_put_hex(val);
}

void ckc_trace_bool(const char *name, bool val)
{
    ckc_trace_put_arg(name);
    ckc_trace_text(val ? "true" : "false");
}

void ckc_trace_parent(enum ckc_node_id node_id)
{
    ckc_trace_put_arg("parent");
    ckc_trace_put_clock(node_id);
}

void ckc_trace_run(void)
{
    ckc_trace_text(")\n");
}

void ckc_trace_result(const char *func, int ret)
{
    ckc_trace_text(func);
    ckc_trace_text(": ");
    if (ret == 0) {
        ckc_trace_text("ok");
    } else {
        ckc_trace_put_error(ret);
    }
    ckc_trace_text("\n");
}

void ckc_trace_clock_result(const char *func, enum ckc_node_id node_id, int ret)
{
    int64_t rate = 0;

    ckc_trace_result(func, ret);
    if ((ret == 0) && ckc_trace_has_readback()) {
        if (ckc_target_get_rate(node_id, &rate) == 0) {
            ckc_trace_text("  rate  ");
            ckc_trace_put_dec(rate);
            ckc_trace_text(" Hz\n");
        }
    }
}

/* Registers */

void ckc_trace_read(uintptr_t addr)
{
    if ((ckc_trace_flags & CKC_TRACE_F_READ) != 0U) {
        ckc_trace_text("  read  ");
        ckc_trace_put_addr(addr);
        ckc_trace_text(" ... ");
    }
}

void ckc_trace_read_done(uintptr_t addr, uint32_t val)
{
    if ((ckc_trace_flags & CKC_TRACE_F_READ) != 0U) {
        ckc_trace_put_hex(val);
        ckc_trace_text("\n");
    }

    ckc_trace_last_addr = addr;
    ckc_trace_last_val = val;
    ckc_trace_last_valid = true;
}

void ckc_trace_write(uintptr_t addr, uint32_t val)
{
    ckc_trace_text("  write ");
    ckc_trace_put_addr(addr);
    ckc_trace_text(": ");
    if (ckc_trace_last_valid && (ckc_trace_last_addr == addr)) {
        ckc_trace_put_hex(ckc_trace_last_val);
        ckc_trace_text(" -> ");
    }
    ckc_trace_put_hex(val);
    ckc_trace_text(" ... ");

    ckc_trace_last_valid = false;
}

void ckc_trace_write_done(void)
{
    ckc_trace_text("done");
}

bool ckc_trace_has_readback(void)
{
    return (ckc_trace_hook != NULL) && ((ckc_trace_flags & CKC_TRACE_F_READBACK) != 0U);
}

void ckc_trace_readback(void)
{
    ckc_trace_text(", reads ");
}

void ckc_trace_readback_done(uint32_t val, bool same)
{
    ckc_trace_put_hex(val);
    if (!same) {
        ckc_trace_text(" (differs)");
    }
}

void ckc_trace_write_end(void)
{
    ckc_trace_text("\n");
}

void ckc_trace_wait(uintptr_t addr, uint32_t mask, uint32_t expected)
{
    ckc_trace_text("  wait  ");
    ckc_trace_put_addr(addr);
    ckc_trace_text(" & ");
    ckc_trace_put_hex(mask);
    ckc_trace_text(" == ");
    ckc_trace_put_hex(expected);
    ckc_trace_text(" ... ");
}

void ckc_trace_wait_done(int ret, uint32_t val)
{
    if (ret == 0) {
        ckc_trace_text("done\n");
    } else {
        ckc_trace_text("timeout, reads ");
        ckc_trace_put_hex(val);
        ckc_trace_text("\n");
    }
}

void ckc_trace_delay(uint32_t us)
{
    ckc_trace_text("  delay ");
    ckc_trace_put_dec((int64_t)us);
    ckc_trace_text(" us ... ");
}

void ckc_trace_delay_done(void)
{
    ckc_trace_text("done\n");
}
#endif
