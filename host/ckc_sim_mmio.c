// SPDX-License-Identifier: BSD-3-Clause
/* Clock register blocks held in RAM: takes the place of ckc_mmio.c in a simulation build. */

#include <stddef.h>
#include <string.h>

#include "ckc_sim.h"
#include "ckc_sim_model.h"
#include "ckc_mmio.h"
#include "ckc_host_target.h"

/* One word array per block; the word type also gives the alignment registers need. */
#define CKC_SIM_REGION(_block, _size, _alias, _title, _map) \
    static uint32_t ckc_sim_##_block[(_size) / 4];
#define CKC_SIM_REGION_ENTRY(_block, _size, _alias, _title, _map) \
    [(_block)] = { ckc_sim_##_block, sizeof(ckc_sim_##_block) },

struct ckc_sim_region {
    uint32_t *regs;
    size_t size;
};

CKC_HOST_SFR_BLOCK_LIST(CKC_SIM_REGION)

static const struct ckc_sim_region ckc_sim_regions[CKC_NUM_SFR_BLOCKS] = { CKC_HOST_SFR_BLOCK_LIST(
    CKC_SIM_REGION_ENTRY) };

static ckc_sim_timeout_hook_t ckc_sim_timeout_hook;
static const char *ckc_sim_fault;
static bool ckc_sim_is_ready;

#ifdef CKC_HOST_REGISTER_MODEL
/* Block of an address if a model stands behind it, else CKC_NUM_SFR_BLOCKS */
static uint32_t ckc_sim_find_model(uintptr_t addr)
{
    uint32_t id;

    for (id = 0; id < CKC_NUM_SFR_BLOCKS; id++) {
        if (addr - (uintptr_t)ckc_sim_regions[id].regs < ckc_sim_regions[id].size &&
            ckc_sim_model_has_block((enum ckc_sfr_block_id)id)) {
            break;
        }
    }

    return id;
}
#endif

void ckc_sim_reset(void)
{
    uint32_t id;

    ckc_sim_is_ready = true;
    ckc_sim_fault = NULL;

    for (id = 0; id < CKC_NUM_SFR_BLOCKS; id++) {
        memset(ckc_sim_regions[id].regs, 0, ckc_sim_regions[id].size);
#ifdef CKC_HOST_REGISTER_MODEL
        if (ckc_sim_model_has_block((enum ckc_sfr_block_id)id)) {
            ckc_sim_model_reset((enum ckc_sfr_block_id)id, ckc_sim_regions[id].regs);
        }
#endif
    }
}

/* Every access starts with the address of the block, so the first one sees the power-on state. */
uintptr_t ckc_mmio_get_base(enum ckc_sfr_block_id block_id)
{
    if (!ckc_sim_is_ready) {
        ckc_sim_reset();
    }

    return (uint32_t)block_id < CKC_NUM_SFR_BLOCKS
               ? (uintptr_t)ckc_sim_regions[(uint32_t)block_id].regs
               : 0;
}

uint32_t ckc_mmio_bus_read32(uintptr_t addr)
{
#ifdef CKC_HOST_REGISTER_MODEL
    uint32_t id = ckc_sim_find_model(addr);

    if (id < CKC_NUM_SFR_BLOCKS) {
        return ckc_sim_model_read((enum ckc_sfr_block_id)id, ckc_sim_regions[id].regs,
                                  (uint32_t)(addr - (uintptr_t)ckc_sim_regions[id].regs));
    }
#endif

    return *(volatile uint32_t *)addr;
}

void ckc_mmio_bus_write32(uintptr_t addr, uint32_t val)
{
#ifdef CKC_HOST_REGISTER_MODEL
    uint32_t id = ckc_sim_find_model(addr);

    if (id < CKC_NUM_SFR_BLOCKS) {
        ckc_sim_model_write((enum ckc_sfr_block_id)id, ckc_sim_regions[id].regs,
                            (uint32_t)(addr - (uintptr_t)ckc_sim_regions[id].regs), val);
        return;
    }
#endif

    *(volatile uint32_t *)addr = val;
}

void ckc_sim_set_timeout_hook(ckc_sim_timeout_hook_t hook)
{
    ckc_sim_timeout_hook = hook;
}

bool ckc_sim_block_is_ram(uint32_t block_id)
{
#if defined(CKC_HOST_REGISTER_MODEL) && !defined(CKC_HOST_REGISTER_MODEL_LOADABLE)
    return !ckc_sim_model_has_block((enum ckc_sfr_block_id)block_id);
#else
    (void)block_id;

    return true;
#endif
}

void ckc_sim_report_fault(const char *text)
{
    if (!ckc_sim_fault) {
        ckc_sim_fault = text;
    }
}

const char *ckc_sim_take_fault(void)
{
    const char *fault = ckc_sim_fault;

    ckc_sim_fault = NULL;

    return fault;
}

/*
 * Nothing changes the status bits of a register that is plain RAM, so a wait for one ends at once:
 * with success, unless the hook lets it time out. The status of a register model is real; it does
 * not change by waiting either.
 */
int ckc_mmio_poll32(uintptr_t addr, uint32_t mask, uint32_t expected)
{
    if (!mask) {
        return 0;
    }
    if (ckc_sim_timeout_hook && ckc_sim_timeout_hook(addr, mask, expected)) {
        return -EBUSY;
    }

#ifdef CKC_HOST_REGISTER_MODEL
    if (ckc_sim_find_model(addr) < CKC_NUM_SFR_BLOCKS) {
        return (ckc_mmio_read32(addr) & mask) == expected ? 0 : -EBUSY;
    }
#endif

    return 0;
}
