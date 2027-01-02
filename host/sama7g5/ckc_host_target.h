/* SPDX-License-Identifier: BSD-3-Clause */
/* SAMA7G5 descriptions used only by the host tools and the register simulation. */

#ifndef CKC_HOST_TARGET_H
#define CKC_HOST_TARGET_H

/* The PMC has indexed, write-only and status registers: ckc_sim_model.c */
#define CKC_HOST_REGISTER_MODEL

/* Register blocks: E(block, size (last offset + 4), alias, title, register map name) */
#define CKC_HOST_SFR_BLOCK_LIST(E) \
    E(PMC__SFR,  0x00F4U, "pmc",  "Power Management Controller", "PMC") \
    E(SCKC__SFR, 0x0004U, "sckc", "Slow Clock Controller",       "SCKC") \
    E(RSTC__SFR, 0x00E8U, "rstc", "Reset Controller",            "RSTC")

/* Bus views: E(path, name, alternative name) */
#define CKC_HOST_MMIO_PATH_LIST(E) \
    E(CKC_MMIO_PATH_SYSTEM, "system", NULL)

/* A node with a source select counts as MUX, also when it has a divider and a switch. */
#define CKC_HOST_NODE_KIND_LIST(E) \
    E(CKC_CLK_TYPE_FIXED,    CKC_TOOL_KIND_FIXED)    \
    E(CKC_CLK_TYPE_EXTERNAL, CKC_TOOL_KIND_EXTERNAL) \
    E(CKC_CLK_TYPE_OSC_MUX,  CKC_TOOL_KIND_MUX)      \
    E(CKC_CLK_TYPE_PLL,      CKC_TOOL_KIND_PLL)      \
    E(CKC_CLK_TYPE_PLL_IO,   CKC_TOOL_KIND_DIV)      \
    E(CKC_CLK_TYPE_FCLK,     CKC_TOOL_KIND_MUX)      \
    E(CKC_CLK_TYPE_RATIO,    CKC_TOOL_KIND_DIV)      \
    E(CKC_CLK_TYPE_MDIV,     CKC_TOOL_KIND_DIV)      \
    E(CKC_CLK_TYPE_MCK,      CKC_TOOL_KIND_MUX)      \
    E(CKC_CLK_TYPE_LINK,     CKC_TOOL_KIND_OTHER)    \
    E(CKC_CLK_TYPE_PCK,      CKC_TOOL_KIND_MUX)      \
    E(CKC_CLK_TYPE_GCLK,     CKC_TOOL_KIND_MUX)      \
    E(CKC_CLK_TYPE_GATE,     CKC_TOOL_KIND_GATE)

#endif /* CKC_HOST_TARGET_H */
