/* SPDX-License-Identifier: BSD-3-Clause */
/* STM32MP23/25 descriptions used only by the host tools and the register simulation. */

#ifndef CKC_HOST_TARGET_H
#define CKC_HOST_TARGET_H

/* Both blocks have status bits, and the RCC has set and clear registers: ckc_sim_model.c */
#define CKC_HOST_REGISTER_MODEL

/* Register blocks: E(block, size (last offset + 4), alias, title, register map name) */
#define CKC_HOST_SFR_BLOCK_LIST(E) \
    E(RCC__SFR, 0x1420U, "rcc", "Reset and Clock Control", "RCC") \
    E(SSC__SFR, 0x0200U, "ssc", "CPU1 Clock Control",      "CA35SS_SSC")

/* Bus views: E(path, name, alternative name) */
#define CKC_HOST_MMIO_PATH_LIST(E) \
    E(CKC_MMIO_PATH_SYSTEM, "system", NULL) \
    E(CKC_MMIO_PATH_SECURE, "secure", NULL)

/* A channel counts as MUX, though it has dividers and a switch as well. */
#define CKC_HOST_NODE_KIND_LIST(E) \
    E(CKC_CLK_TYPE_FIXED,    CKC_TOOL_KIND_FIXED)    \
    E(CKC_CLK_TYPE_MSI,      CKC_TOOL_KIND_FIXED)    \
    E(CKC_CLK_TYPE_EXTERNAL, CKC_TOOL_KIND_EXTERNAL) \
    E(CKC_CLK_TYPE_LINK,     CKC_TOOL_KIND_OTHER)    \
    E(CKC_CLK_TYPE_PLL,      CKC_TOOL_KIND_PLL)      \
    E(CKC_CLK_TYPE_CHANNEL,  CKC_TOOL_KIND_MUX)      \
    E(CKC_CLK_TYPE_DIV,      CKC_TOOL_KIND_DIV)      \
    E(CKC_CLK_TYPE_MUX,      CKC_TOOL_KIND_MUX)      \
    E(CKC_CLK_TYPE_GATE,     CKC_TOOL_KIND_GATE)

#endif /* CKC_HOST_TARGET_H */
