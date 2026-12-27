/* SPDX-License-Identifier: BSD-3-Clause */
/* Helpers shared by the ckc-* host tools. */

#ifndef CKC_APP_H
#define CKC_APP_H

#include <stddef.h>

#include "ckc.h"
#include "ckc_tool.h"

/* Number of clock nodes, or 0 when the target has no host tool support. */
uint32_t ckc_app_num_nodes(void);

/* Node by case-insensitive name or by numeric ID. */
int ckc_app_lookup_node(const char *text, enum ckc_node_id *node_id);

/* register block by alias, register map name or numeric ID. */
int ckc_app_lookup_sfr_block(const char *text, enum ckc_sfr_block_id *block_id);

const char *ckc_app_sfr_block_title(enum ckc_sfr_block_id block_id);
const char *ckc_app_sfr_block_reg_map_name(enum ckc_sfr_block_id block_id);

/* MMIO path by name or alias, e.g. "system" or "ap". */
int ckc_app_lookup_mmio_path(const char *text, enum ckc_mmio_path *path);

const char *ckc_app_mmio_path_name(enum ckc_mmio_path path);

/* "48000000", "48MHz", "48M", "0.5GHz", "32.768kHz", ... */
int ckc_app_parse_rate(const char *text, int64_t *rate);

void ckc_app_print_clock_list(void);

/* Call first: sets up stdout and sends the text of the tool API to it. */
void ckc_app_init(void);

/* Both texts are the same but for upper and lower case. */
int ckc_app_str_equal(const char *left, const char *right);

#endif /* CKC_APP_H */
