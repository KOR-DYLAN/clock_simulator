/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Changes behind ckc.h, without the trace and without opening a write protection: ckc_core.c does
 * both first. host/ calls them directly. Pointers are never NULL.
 */

#ifndef CKC_TARGET_H
#define CKC_TARGET_H

#include "ckc.h"

/* ckc_rate.c */
int ckc_target_determine_rate(enum ckc_node_id node_id, struct ckc_rate_request *request,
                              uint32_t flags);
int ckc_target_set_rate(enum ckc_node_id node_id, int64_t rate, uint32_t flags);

/* ckc_target.c */
int ckc_target_set_parent(enum ckc_node_id node_id, enum ckc_node_id parent_id);
int ckc_target_set_enable(enum ckc_node_id node_id, bool enable);
int ckc_target_mux_set_value(enum ckc_node_id node_id, uint32_t value);
int ckc_target_div_set_value(enum ckc_node_id node_id, uint32_t value);
int ckc_target_gate_set_enable(enum ckc_node_id node_id, bool enable);

#endif /* CKC_TARGET_H */
