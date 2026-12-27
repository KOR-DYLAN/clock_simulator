/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * ckc-summary: load subsystem clock state from a binary register dump or a JSON
 * configuration, then print the clock summary of that subsystem.
 */

#ifndef SUMMARY_H
#define SUMMARY_H

#include "ckc_app.h"

/* summary_load.c */
int summary_path_is_json(const char *path);
int summary_load_bin(const char *path, enum ckc_sfr_block_id block_id);
int summary_load_json(const char *path, enum ckc_sfr_block_id *block_id, const char **title);

#endif /* SUMMARY_H */
