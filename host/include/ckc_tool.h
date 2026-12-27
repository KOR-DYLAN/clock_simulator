/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Clock tool API.
 *
 * Chip-independent access to the clock tree, the register blocks and the register programming
 * sequences for host tools. A target without support for a function returns -EOPNOTSUPP.
 */

#ifndef CKC_TOOL_H
#define CKC_TOOL_H

#include <stddef.h>

#include "ckc.h"
#include "ckc_sfr_block.h"
#include "ckc_mmio_path.h"

enum ckc_tool_node_kind {
    CKC_TOOL_KIND_FIXED = 0, /* on-chip oscillator */
    CKC_TOOL_KIND_EXTERNAL,  /* board/pin-fed source */
    CKC_TOOL_KIND_PLL,
    CKC_TOOL_KIND_MUX,
    CKC_TOOL_KIND_DIV,
    CKC_TOOL_KIND_GATE,
    CKC_TOOL_KIND_OTHER
};

/* What a field of union ckc_pll_config does */
enum ckc_tool_pll_field_kind {
    CKC_TOOL_PLL_FIELD_OPTION = 0,
    CKC_TOOL_PLL_FIELD_RATIO,   /* takes part in the ratio of output to input */
    CKC_TOOL_PLL_FIELD_REF_DIV, /* the same, and divides the reference clock */
    CKC_TOOL_PLL_FIELD_SPREAD   /* belongs to the spread spectrum modulation */
};

struct ckc_tool_pll_field {
    const char *name;
    enum ckc_tool_pll_field_kind kind;
    uint16_t offset; /* in union ckc_pll_config */
    uint16_t size;   /* 1: uint8_t, 2: uint16_t, 8: int64_t */
    int32_t min;     /* limits of the register field */
    int32_t max;
};

/* Spread spectrum modulation in physical units */
struct ckc_tool_spread {
    bool enable;
    uint32_t freq;  /* Hz */
    uint32_t depth; /* 0.0001 % of the rate */
};

/* How the settings of a PLL model are described to the tools; host/<chipset>/ckc_tool_pll.c */
struct ckc_tool_pll_format {
    const struct ckc_tool_pll_field *fields;
    uint32_t num_fields;
    const char *formula;  /* rate from fin, the reference rate, and the field names */
    uint32_t lock_cycles; /* longest lock time: cycles behind the reference divider, */
    uint32_t lock_us;     /* and a fixed part */

    /*
     * Both are NULL for a PLL without modulation. set_spread() writes the nearest possible values
     * to config, or gives -ERANGE; enable is ignored and stays as it is in config.
     */
    void (*get_spread)(const union ckc_pll_config *config, int64_t ref_rate,
                       struct ckc_tool_spread *spread);
    int (*set_spread)(union ckc_pll_config *config, int64_t ref_rate,
                      const struct ckc_tool_spread *spread);
};

struct ckc_tool_node_info {
    const char *name;
    enum ckc_tool_node_kind kind;
    enum ckc_sfr_block_id block_id;
    uint16_t num_parents;
    const struct ckc_tool_pll_format *pll_format; /* NULL if not a PLL */
};

struct ckc_tool_sfr_block_info {
    const char *alias;        /* short name, e.g. "smu" */
    const char *title;        /* summary title, e.g. "Main Clock Controller" */
    const char *reg_map_name; /* register map name, e.g. "MAIN_CCU" */
};

struct ckc_tool_mmio_path_info {
    const char *name;  /* e.g. "system" */
    const char *alias; /* alternative name, NULL if none */
};

/* One register write of a programming sequence */
struct ckc_tool_reg_write {
    enum ckc_node_id node_id; /* node that owns the register */
    enum ckc_sfr_block_id block_id;
    uint32_t phys_addr; /* block base on the selected path + offset */
    uint16_t offset;
    uint32_t value;
    const char *clock_name;
    const char *reg_name;
};

/* Caller-supplied text output callback used by ckc_show_clock_summary(). */
typedef void (*ckc_log_hook_t)(const char *str);

/* Clock tree and register blocks */

int ckc_get_num_nodes(uint32_t *num_nodes);

int ckc_get_node_info(enum ckc_node_id node_id, struct ckc_tool_node_info *info);

int ckc_get_sfr_block_info(enum ckc_sfr_block_id block_id, struct ckc_tool_sfr_block_info *info);

int ckc_get_mmio_path_info(enum ckc_mmio_path path, struct ckc_tool_mmio_path_info *info);

int64_t ckc_tool_pll_load_field(const union ckc_pll_config *config,
                                const struct ckc_tool_pll_field *field);

void ckc_tool_pll_store_field(union ckc_pll_config *config, const struct ckc_tool_pll_field *field,
                              int64_t value);

/* Register contents */

int ckc_get_sfr_size(enum ckc_sfr_block_id block_id, uint32_t *size);

int ckc_load_sfr_image(enum ckc_sfr_block_id block_id, const uint8_t *data, uint32_t size);

int ckc_write_sfr(enum ckc_sfr_block_id block_id, uint32_t offset, uint32_t value);

/* Clock setup and register sequences */

int ckc_setup_clock(enum ckc_node_id node_id, int64_t rate, enum ckc_node_id *pll_id);

int ckc_setup_pll_then_leaf(enum ckc_node_id pll_id, int64_t pll_rate, enum ckc_node_id leaf_id,
                            int64_t leaf_rate);

int ckc_dump_node_regs(enum ckc_node_id node_id, enum ckc_mmio_path path,
                       struct ckc_tool_reg_write *writes, uint32_t capacity, uint32_t *count);

int ckc_format_reg_detail(const struct ckc_tool_reg_write *write, char *buf, uint32_t buf_size);

/* Clock tree listing */

void ckc_set_log_hook(ckc_log_hook_t hook);

int ckc_show_clock_summary(const char *name, enum ckc_sfr_block_id block_id);

#endif /* CKC_TOOL_H */
