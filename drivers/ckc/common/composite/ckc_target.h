/* SPDX-License-Identifier: BSD-3-Clause */
/* What <chipset>/composite/ckc_target.c implements behind ckc.h; pointers are never NULL. */

#ifndef CKC_TARGET_H
#define CKC_TARGET_H

#include "ckc.h"

void ckc_target_init(void);

int ckc_target_determine_rate(enum ckc_node_id node_id, struct ckc_rate_request *request,
                              uint32_t flags);
int ckc_target_set_rate(enum ckc_node_id node_id, int64_t rate, uint32_t flags);
int ckc_target_get_rate(enum ckc_node_id node_id, int64_t *rate);
int ckc_target_parent_to_rate_flags(enum ckc_node_id node_id, enum ckc_node_id parent_id,
                                    uint32_t *flags);

int ckc_target_set_parent(enum ckc_node_id node_id, enum ckc_node_id parent_id);
int ckc_target_get_parent(enum ckc_node_id node_id, enum ckc_node_id *parent_id);
int ckc_target_get_possible_parents(enum ckc_node_id node_id, enum ckc_node_id *parent_ids,
                                    uint16_t max_parents, uint16_t *num_parents);

int ckc_target_set_enable(enum ckc_node_id node_id, bool enable);
int ckc_target_get_enable(enum ckc_node_id node_id, bool *enable);
bool ckc_target_is_reserved_node(enum ckc_node_id node_id);

int ckc_target_mux_set_value(enum ckc_node_id node_id, uint32_t value);
int ckc_target_mux_get_value(enum ckc_node_id node_id, uint32_t *value);
int ckc_target_div_set_value(enum ckc_node_id node_id, uint32_t value);
int ckc_target_div_get_value(enum ckc_node_id node_id, uint32_t *value);
int ckc_target_gate_set_enable(enum ckc_node_id node_id, bool enable);
int ckc_target_gate_get_enable(enum ckc_node_id node_id, bool *enable);

#endif /* CKC_TARGET_H */
