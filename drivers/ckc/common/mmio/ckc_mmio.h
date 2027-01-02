/* SPDX-License-Identifier: BSD-3-Clause */
/* Register access. */

#ifndef CKC_MMIO_H
#define CKC_MMIO_H

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

#include "ckc_sfr_block.h"
#include "ckc_trace_bus.h"

/* Base address of every register block; <chipset>/mmio/ckc_target_mmio.c */
extern const uintptr_t ckc_mmio_base[CKC_NUM_SFR_BLOCKS];

/* Base address of a register block, or 0 for an unknown block */
uintptr_t ckc_mmio_get_base(enum ckc_sfr_block_id block_id);

/* Wait until (register & mask) == expected; -EBUSY when that never happens */
int ckc_mmio_poll32(uintptr_t addr, uint32_t mask, uint32_t expected);

/* CONFIG_MMIO_FENCE names a function of the build, for a compiler without this assembler. */
static inline void ckc_mmio_fence(void)
{
#if defined(CONFIG_MMIO_FENCE)
    CONFIG_MMIO_FENCE();
#elif defined(__aarch64__)
    __asm__ volatile("dmb osh" ::: "memory");
#elif defined(__arm__)
    __asm__ volatile("dmb" ::: "memory");
#else
    __asm__ volatile("" ::: "memory");
#endif
}

/*
 * One bus access. With CONFIG_MMIO_ACCESSORS the build supplies both functions; the simulation does
 * so, and a system that has access functions of its own can too.
 */
#ifdef CONFIG_MMIO_ACCESSORS
uint32_t ckc_mmio_bus_read32(uintptr_t addr);
void ckc_mmio_bus_write32(uintptr_t addr, uint32_t val);
#else
static inline uint32_t ckc_mmio_bus_read32(uintptr_t addr)
{
    uint32_t val;

#if defined(__aarch64__)
    __asm__ volatile("ldr %w0, [%1]" : "=r"(val) : "r"(addr));
#elif defined(__arm__)
    __asm__ volatile("ldr %0, [%1]" : "=r"(val) : "r"(addr));
#else
    val = *(volatile uint32_t *)addr;
#endif

    return val;
}

static inline void ckc_mmio_bus_write32(uintptr_t addr, uint32_t val)
{
#if defined(__aarch64__)
    __asm__ volatile("str %w0, [%1]" : : "r"(val), "r"(addr));
#elif defined(__arm__)
    __asm__ volatile("str %0, [%1]" : : "r"(val), "r"(addr));
#else
    *(volatile uint32_t *)addr = val;
#endif
}
#endif

/* For a wait, which reads too often for the trace */
static inline uint32_t ckc_mmio_read32_quiet(uintptr_t addr)
{
    uint32_t val = ckc_mmio_bus_read32(addr);

    ckc_mmio_fence();

    return val;
}

static inline uint32_t ckc_mmio_read32(uintptr_t addr)
{
    uint32_t val;

    ckc_trace_read(addr);
    val = ckc_mmio_read32_quiet(addr);
    ckc_trace_read_done(addr, val);

    return val;
}

/* Tells whether the bits of mask read back as they are in val. */
static inline bool ckc_mmio_verify32(uintptr_t addr, uint32_t val, uint32_t mask)
{
    uint32_t reg;
    bool same;

    ckc_trace_readback();
    reg = ckc_mmio_read32_quiet(addr);
    same = ((reg ^ val) & mask) == 0U;
    ckc_trace_readback_done(reg, same);

    return same;
}

/* With CONFIG_MMIO_READBACK, -EIO tells that a bit of verify_mask does not read back as written. */
static inline int ckc_mmio_write32(uintptr_t addr, uint32_t val, uint32_t verify_mask)
{
    int ret = 0;

    ckc_trace_write(addr, val);
    ckc_mmio_fence();
    ckc_mmio_bus_write32(addr, val);
    ckc_trace_write_done();

#ifdef CONFIG_MMIO_READBACK
    if (verify_mask != 0U) {
        if (!ckc_mmio_verify32(addr, val, verify_mask)) {
            ret = -EIO;
        }
    }
#else
    if ((verify_mask != 0U) && ckc_trace_has_readback()) {
        /* for the trace alone */
        (void)ckc_mmio_verify32(addr, val, verify_mask);
    }
#endif
    ckc_trace_write_end();

    return ret;
}

#endif /* CKC_MMIO_H */
