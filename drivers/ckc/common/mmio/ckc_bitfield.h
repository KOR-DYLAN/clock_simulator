/* SPDX-License-Identifier: BSD-3-Clause */
/* Register field helpers: a field is described by its mask alone. */

#ifndef CKC_BITFIELD_H
#define CKC_BITFIELD_H

#include <stdint.h>

#define BIT(n)        (1U << (n))
#define GENMASK(h, l) ((0xFFFFFFFFU >> (31U - (h))) & (0xFFFFFFFFU << (l)))

/* Scaling by the lowest mask bit is a shift; compilers emit it as one for a constant mask. */
static inline uint32_t ckc_field_get(uint32_t mask, uint32_t reg)
{
    return mask ? (reg & mask) / (mask & (~mask + 1U)) : 0;
}

static inline uint32_t ckc_field_prep(uint32_t mask, uint32_t val)
{
    return (val * (mask & (~mask + 1U))) & mask;
}

#endif /* CKC_BITFIELD_H */
