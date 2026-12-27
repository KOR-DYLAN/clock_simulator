/* SPDX-License-Identifier: BSD-3-Clause */
/* STM32MP23/25 write protection of RCC_BDCR in the register model. */

#ifndef CKC_SIM_BACKUP_H
#define CKC_SIM_BACKUP_H

#include <stdbool.h>

/* true: writes have no effect, as with DBD3P = 0 in PWR_BDCR1. ckc_sim_reset() ends it. */
void ckc_sim_protect_backup(bool protect);

#endif /* CKC_SIM_BACKUP_H */
