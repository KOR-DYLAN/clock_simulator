/* SPDX-License-Identifier: BSD-3-Clause */
/* Control of the simulated clock registers. */

#ifndef CKC_SIM_H
#define CKC_SIM_H

#include <stdbool.h>
#include <stdint.h>

/* Return: true to let the wait for (register & mask) == expected time out */
typedef bool (*ckc_sim_timeout_hook_t)(uintptr_t addr, uint32_t mask, uint32_t expected);

/* Called for every status wait of the driver; NULL lets every wait succeed */
void ckc_sim_set_timeout_hook(ckc_sim_timeout_hook_t hook);

/* Put every register back to its power-on value */
void ckc_sim_reset(void);

/* Can registers of the block be loaded from a memory image? Not if a model stands behind them. */
bool ckc_sim_block_is_ram(uint32_t block_id);

/*
 * First access since the last call that broke a rule of the data sheet, or NULL. Only chips with a
 * register model check their rules.
 */
const char *ckc_sim_take_fault(void);

#endif /* CKC_SIM_H */
