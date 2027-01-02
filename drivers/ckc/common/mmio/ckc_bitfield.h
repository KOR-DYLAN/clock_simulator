/* SPDX-License-Identifier: BSD-3-Clause */
/* Register field helpers: a field is described by its mask alone. */

#ifndef CKC_BITFIELD_H
#define CKC_BITFIELD_H

#include <stdint.h>

/* The casts keep the shifts in 32 bits: MISRA C takes a plain 1U for a value of 8 bits. */
#define BIT(n) ((uint32_t)1U << (n))
#define GENMASK(h, l) \
    (((uint32_t)0xFFFFFFFFU >> (31U - (uint32_t)(h))) & ((uint32_t)0xFFFFFFFFU << (l)))

/* Scaling by the lowest mask bit is a shift; compilers emit it as one for a constant mask. */
static inline uint32_t ckc_field_get(uint32_t mask, uint32_t reg)
{
    return (mask != 0U) ? ((reg & mask) / (mask & (~mask + 1U))) : 0U;
}

/* Largest value of a field */
static inline uint32_t ckc_field_max(uint32_t mask)
{
    return ckc_field_get(mask, mask);
}

static inline uint32_t ckc_field_prep(uint32_t mask, uint32_t val)
{
    return (val * (mask & (~mask + 1U))) & mask;
}

#endif /* CKC_BITFIELD_H */
