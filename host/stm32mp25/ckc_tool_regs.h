/* SPDX-License-Identifier: BSD-3-Clause */
/* STM32MP23/25 register names. */

#ifndef CKC_TOOL_REGS_H
#define CKC_TOOL_REGS_H

#include <stdint.h>

struct ckc_tool_reg_name {
    uint16_t offset;
    const char *name;
};

extern const struct ckc_tool_reg_name ckc_rcc_reg_names[];
extern const uint32_t ckc_num_rcc_reg_names;

#endif /* CKC_TOOL_REGS_H */
