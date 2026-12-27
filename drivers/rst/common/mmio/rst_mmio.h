/* SPDX-License-Identifier: BSD-3-Clause */
/* Register access of the reset driver. */

#ifndef RST_MMIO_H
#define RST_MMIO_H

#include <errno.h>
#include <stdint.h>

#include "rst_sfr_block.h"

/* Base address of every register block; <chipset>/mmio/rst_target_mmio.c */
extern const uintptr_t rst_mmio_base[RST_NUM_SFR_BLOCKS];

/* Base address of a register block, or 0 for an unknown block */
uintptr_t rst_mmio_get_base(enum rst_sfr_block_id block_id);

/* CONFIG_MMIO_FENCE names a function of the build, for a compiler without this assembler. */
static inline void rst_mmio_fence(void)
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

static inline uint32_t rst_mmio_read32(uintptr_t addr)
{
    uint32_t val;

#if defined(__aarch64__)
    __asm__ volatile("ldr %w0, [%1]" : "=r"(val) : "r"(addr));
#elif defined(__arm__)
    __asm__ volatile("ldr %0, [%1]" : "=r"(val) : "r"(addr));
#else
    val = *(volatile uint32_t *)addr;
#endif
    rst_mmio_fence();

    return val;
}

/* With CONFIG_MMIO_READBACK, -EIO tells that a bit of verify_mask does not read back as written. */
static inline int rst_mmio_write32(uintptr_t addr, uint32_t val, uint32_t verify_mask)
{
    int ret = 0;

    rst_mmio_fence();
#if defined(__aarch64__)
    __asm__ volatile("str %w0, [%1]" : : "r"(val), "r"(addr));
#elif defined(__arm__)
    __asm__ volatile("str %0, [%1]" : : "r"(val), "r"(addr));
#else
    *(volatile uint32_t *)addr = val;
#endif

#ifdef CONFIG_MMIO_READBACK
    if (verify_mask != 0U) {
        if (((rst_mmio_read32(addr) ^ val) & verify_mask) != 0U) {
            ret = -EIO;
        }
    }
#else
    (void)verify_mask;
#endif

    return ret;
}

#endif /* RST_MMIO_H */
