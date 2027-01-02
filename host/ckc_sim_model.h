/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Register model of a chip: what its registers do beyond keeping the value written.
 *
 * Optional. A chip with a model defines CKC_HOST_REGISTER_MODEL in ckc_host_target.h and has these
 * functions in host/<chipset>/ckc_sim_model.c. Every access of the driver then goes through them,
 * and a status wait succeeds only when the model shows the status. A model that keeps all of its state
 * in the RAM of the blocks also defines CKC_HOST_REGISTER_MODEL_LOADABLE; a register dump can be
 * loaded into it.
 */

#ifndef CKC_SIM_MODEL_H
#define CKC_SIM_MODEL_H

#include <stdbool.h>
#include <stdint.h>

#include "ckc_sfr_block.h"

/* false: the block is plain RAM */
bool ckc_sim_model_has_block(enum ckc_sfr_block_id block_id);

/* Power-on state; regs is the RAM of the block, one word per register, and holds zeros. */
void ckc_sim_model_reset(enum ckc_sfr_block_id block_id, uint32_t *regs);

uint32_t ckc_sim_model_read(enum ckc_sfr_block_id block_id, uint32_t *regs, uint32_t offset);
void ckc_sim_model_write(enum ckc_sfr_block_id block_id, uint32_t *regs, uint32_t offset,
                         uint32_t val);

/* For the model: tell that the driver broke a rule of the data sheet. ckc_sim_mmio.c */
void ckc_sim_report_fault(const char *text);

#endif /* CKC_SIM_MODEL_H */
