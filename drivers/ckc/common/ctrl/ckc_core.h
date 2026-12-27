/* SPDX-License-Identifier: BSD-3-Clause */
/* Services of the caller's environment. */

#ifndef CKC_CORE_H
#define CKC_CORE_H

#include <stdint.h>

/* Both do nothing until ckc_set_lock_ops(). */
void ckc_lock(void);
void ckc_unlock(void);

/* Returns at once until ckc_set_delay_us_hook(). */
void ckc_delay_us(uint32_t us);

#endif /* CKC_CORE_H */
