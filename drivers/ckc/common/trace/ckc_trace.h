/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Trace of the calls that change something, for ckc_set_trace_hook(). See ckc_trace_bus.h for the
 * registers.
 *
 *   ckc_trace_clock("ckc_set_rate", node_id);
 *   ckc_trace_dec("rate", rate);
 *   ckc_trace_run();
 *   ...
 *   ckc_trace_clock_result("ckc_set_rate", node_id, ret);
 *
 * All of it is out before the function touches a register. Without CONFIG_TRACE nothing is left.
 */

#ifndef CKC_TRACE_H
#define CKC_TRACE_H

#include <stdbool.h>
#include <stdint.h>

#include "ckc_node.h"
#include "rst_node.h"

#ifdef CONFIG_TRACE
/* The name of the function, and what it is called for */
void ckc_trace_call(const char *func);
void ckc_trace_id(const char *func, int64_t id);
void ckc_trace_clock(const char *func, enum ckc_node_id node_id);
void ckc_trace_module(const char *func, enum rst_node_id node_id);

/* A further argument */
void ckc_trace_dec(const char *name, int64_t val);
void ckc_trace_hex(const char *name, uint32_t val);
void ckc_trace_bool(const char *name, bool val);
void ckc_trace_parent(enum ckc_node_id node_id);

/* The function starts its work */
void ckc_trace_run(void);

/* What the function returns; for a clock also its rate, with CKC_TRACE_F_READBACK */
void ckc_trace_result(const char *func, int ret);
void ckc_trace_clock_result(const char *func, enum ckc_node_id node_id, int ret);
#else
static inline void ckc_trace_call(const char *func)
{
    (void)func;
}

static inline void ckc_trace_id(const char *func, int64_t id)
{
    (void)func;
    (void)id;
}

static inline void ckc_trace_clock(const char *func, enum ckc_node_id node_id)
{
    (void)func;
    (void)node_id;
}

static inline void ckc_trace_module(const char *func, enum rst_node_id node_id)
{
    (void)func;
    (void)node_id;
}

static inline void ckc_trace_dec(const char *name, int64_t val)
{
    (void)name;
    (void)val;
}

static inline void ckc_trace_hex(const char *name, uint32_t val)
{
    (void)name;
    (void)val;
}

static inline void ckc_trace_bool(const char *name, bool val)
{
    (void)name;
    (void)val;
}

static inline void ckc_trace_parent(enum ckc_node_id node_id)
{
    (void)node_id;
}

static inline void ckc_trace_run(void)
{
}

static inline void ckc_trace_result(const char *func, int ret)
{
    (void)func;
    (void)ret;
}

static inline void ckc_trace_clock_result(const char *func, enum ckc_node_id node_id, int ret)
{
    (void)func;
    (void)node_id;
    (void)ret;
}
#endif

#endif /* CKC_TRACE_H */
