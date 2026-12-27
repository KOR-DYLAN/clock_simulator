// SPDX-License-Identifier: BSD-3-Clause
/* Clock tool information and register image access. */

#include "ckc_host_target.h"
#include "ckc_clock.h"
#include "ckc_target.h"
#include "ckc_tool_internal.h"
#include "ckc_host_mmio.h"
#include "ckc_sim.h"

#ifndef CONFIG_NODE_NAMES
#error "The host tools need CONFIG_NODE_NAMES"
#endif

#define CKC_HOST_BLOCK_SIZE(_block, _size, _alias, _title, _map) [(_block)] = (_size),
#define CKC_HOST_BLOCK_INFO(_block, _size, _alias, _title, _map) \
    [(_block)] = { (_alias), (_title), (_map) },
#define CKC_HOST_PATH_INFO(_path, _name, _alias) [(_path)] = { (_name), (_alias) },
#define CKC_HOST_MAP(_from, _to)                 [(_from)] = (_to),

#define CKC_HOST_ARRAY_LEN(_array) ((uint32_t)(sizeof(_array) / sizeof((_array)[0])))

/* Rows are bus views in enum ckc_mmio_path order. */
static const uint32_t ckc_host_block_phys[CKC_NUM_SFR_BLOCKS][CKC_NUM_MMIO_PATH] = {
#define CKC_HOST_BLOCK_PHYS(_block, ...) [(_block)] = { __VA_ARGS__ },
    CKC_TARGET_MMIO_BASE_LIST(CKC_HOST_BLOCK_PHYS)
};

static const uint32_t ckc_host_block_size[CKC_NUM_SFR_BLOCKS] = { CKC_HOST_SFR_BLOCK_LIST(
    CKC_HOST_BLOCK_SIZE) };

static const struct ckc_tool_sfr_block_info ckc_host_block_info[CKC_NUM_SFR_BLOCKS] = {
    CKC_HOST_SFR_BLOCK_LIST(CKC_HOST_BLOCK_INFO)
};

static const struct ckc_tool_mmio_path_info ckc_host_path_info[CKC_NUM_MMIO_PATH] = {
    CKC_HOST_MMIO_PATH_LIST(CKC_HOST_PATH_INFO)
};

static const enum ckc_tool_node_kind ckc_host_node_kind[] = { CKC_HOST_NODE_KIND_LIST(
    CKC_HOST_MAP) };

uintptr_t ckc_mmio_get_phys(enum ckc_sfr_block_id block_id, enum ckc_mmio_path path)
{
    if ((uint32_t)block_id >= CKC_NUM_SFR_BLOCKS || (uint32_t)path >= CKC_NUM_MMIO_PATH) {
        return 0;
    }

    return ckc_host_block_phys[block_id][path];
}

uint32_t ckc_mmio_get_size(enum ckc_sfr_block_id block_id)
{
    return (uint32_t)block_id < CKC_NUM_SFR_BLOCKS ? ckc_host_block_size[block_id] : 0;
}

/* A divided PLL output is reported as such; ckc_get_parent folds it into the PLL. */
enum ckc_node_id ckc_host_get_parent(enum ckc_node_id node_id)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    uint32_t sel = 0;

    if (!clk || (clk->num_parents != 1 && ckc_target_mux_get_value(node_id, &sel))) {
        return CKC_INVALID_NODE_ID;
    }

    return ckc_clock_get_parent(clk, sel);
}

int ckc_target_get_num_nodes(uint32_t *num_nodes)
{
    *num_nodes = (uint32_t)NUM_CKC_NODE;

    return 0;
}

int ckc_target_get_node_info(enum ckc_node_id node_id, struct ckc_tool_node_info *info)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);

    if (!clk) {
        return -ENOENT;
    }

    info->name = clk->name;
    info->block_id = (enum ckc_sfr_block_id)clk->block_id;
    info->num_parents = clk->num_parents;
    info->kind = CKC_TOOL_KIND_OTHER;
    info->pll_format = NULL;

    if (clk->type < CKC_HOST_ARRAY_LEN(ckc_host_node_kind)) {
        info->kind = ckc_host_node_kind[clk->type];
    }
    if (clk->type == CKC_CLK_TYPE_PLL) {
        info->pll_format = &ckc_host_pll_formats[clk->sfr_type];
    }

    return 0;
}

int ckc_target_get_sfr_block_info(enum ckc_sfr_block_id block_id,
                                  struct ckc_tool_sfr_block_info *info)
{
    if ((uint32_t)block_id >= CKC_NUM_SFR_BLOCKS) {
        return -ERANGE;
    }

    *info = ckc_host_block_info[block_id];

    return 0;
}

int ckc_target_get_mmio_path_info(enum ckc_mmio_path path, struct ckc_tool_mmio_path_info *info)
{
    if ((uint32_t)path >= CKC_NUM_MMIO_PATH) {
        return -ERANGE;
    }

    *info = ckc_host_path_info[path];

    return 0;
}

int ckc_target_get_sfr_size(enum ckc_sfr_block_id block_id, uint32_t *size)
{
    if (!ckc_mmio_get_base(block_id)) {
        return -ENXIO;
    }

    *size = ckc_mmio_get_size(block_id);

    return 0;
}

/* Clearing a whole register block is only meaningful on simulated registers. */
int ckc_target_load_sfr_image(enum ckc_sfr_block_id block_id, const uint8_t *data, uint32_t size)
{
#ifdef CONFIG_SIMULATION
    uint8_t *base = (uint8_t *)ckc_mmio_get_base(block_id);
    uint32_t block_size = ckc_mmio_get_size(block_id);
    uint32_t idx;

    if (!base) {
        return -ENXIO;
    }
    if (size > block_size) {
        return -ERANGE;
    }
    if (!ckc_sim_block_is_ram((uint32_t)block_id)) {
        return -EOPNOTSUPP;
    }

    for (idx = 0; idx < block_size; idx++) {
        base[idx] = idx < size ? data[idx] : 0;
    }

    return 0;
#else
    (void)block_id;
    (void)data;
    (void)size;

    return -EOPNOTSUPP;
#endif
}

int ckc_target_write_sfr(enum ckc_sfr_block_id block_id, uint32_t offset, uint32_t value)
{
    uintptr_t base = ckc_mmio_get_base(block_id);
    uint32_t block_size = ckc_mmio_get_size(block_id);

    if (!base) {
        return -ENXIO;
    }
    if (block_size < 4 || offset > block_size - 4) {
        return -ERANGE;
    }

    return ckc_mmio_write32(base + offset, value, 0);
}
