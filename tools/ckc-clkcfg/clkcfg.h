/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * ckc-clkcfg: configure a clock through the driver API, then list the register
 * writes that reproduce the resulting state.
 */

#ifndef CLKCFG_H
#define CLKCFG_H

#include "ckc_app.h"

#define CLKCFG_DETAIL_MAX 96U

/* clkcfg_print.c */
void clkcfg_print_writes(const char *title, const struct ckc_tool_reg_write *writes,
                         uint32_t count);

#endif /* CLKCFG_H */
