/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Trace of register accesses, waits and delays, for ckc_mmio.h.
 *
 * Each has a function before and one after it, so that the last text tells where the chip hangs.
 */

#ifndef CKC_TRACE_BUS_H
#define CKC_TRACE_BUS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef CONFIG_TRACE
void ckc_trace_read(uintptr_t addr);
void ckc_trace_read_done(uintptr_t addr, uint32_t val);

/* A write, then with ckc_trace_has_readback() the register after it, then the end of the line */
void ckc_trace_write(uintptr_t addr, uint32_t val);
void ckc_trace_write_done(void);
bool ckc_trace_has_readback(void);
void ckc_trace_readback(void);
void ckc_trace_readback_done(uint32_t val, bool same);
void ckc_trace_write_end(void);

/* val: the register as it was read last */
void ckc_trace_wait(uintptr_t addr, uint32_t mask, uint32_t expected);
void ckc_trace_wait_done(int ret, uint32_t val);

void ckc_trace_delay(uint32_t us);
void ckc_trace_delay_done(void);
#else
static inline void ckc_trace_read(uintptr_t addr)
{
    (void)addr;
}

static inline void ckc_trace_read_done(uintptr_t addr, uint32_t val)
{
    (void)addr;
    (void)val;
}

static inline void ckc_trace_write(uintptr_t addr, uint32_t val)
{
    (void)addr;
    (void)val;
}

static inline void ckc_trace_write_done(void)
{
}

static inline bool ckc_trace_has_readback(void)
{
    return false;
}

static inline void ckc_trace_readback(void)
{
}

static inline void ckc_trace_readback_done(uint32_t val, bool same)
{
    (void)val;
    (void)same;
}

static inline void ckc_trace_write_end(void)
{
}

static inline void ckc_trace_wait(uintptr_t addr, uint32_t mask, uint32_t expected)
{
    (void)addr;
    (void)mask;
    (void)expected;
}

static inline void ckc_trace_wait_done(int ret, uint32_t val)
{
    (void)ret;
    (void)val;
}

static inline void ckc_trace_delay(uint32_t us)
{
    (void)us;
}

static inline void ckc_trace_delay_done(void)
{
}
#endif

#endif /* CKC_TRACE_BUS_H */
