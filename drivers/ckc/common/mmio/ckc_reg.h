/* SPDX-License-Identifier: BSD-3-Clause */
/* Register changes that keep the other bits. */

#ifndef CKC_REG_H
#define CKC_REG_H

#include <stdint.h>

/* Clear the bits of clear, then set those of set */
int ckc_reg_modify(uintptr_t addr, uint32_t clear, uint32_t set);

/* ckc_reg_modify() between two waits for the busy bits to clear; busy 0 means no wait */
int ckc_reg_update(uintptr_t addr, uint32_t clear, uint32_t set, uint32_t busy);

/* Write a field with ckc_reg_update(); -ERANGE when val does not fit in mask */
int ckc_reg_set_field(uintptr_t addr, uint32_t mask, uint32_t val, uint32_t busy);

#endif /* CKC_REG_H */
