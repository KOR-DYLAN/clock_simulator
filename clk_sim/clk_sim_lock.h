/* SPDX-License-Identifier: BSD-3-Clause */
/* The lock around every call of the library. */

#ifndef CLK_SIM_LOCK_H
#define CLK_SIM_LOCK_H

void clk_sim_lock(void);
void clk_sim_unlock(void);

#endif /* CLK_SIM_LOCK_H */
