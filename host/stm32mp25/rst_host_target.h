/* SPDX-License-Identifier: BSD-3-Clause */
/* STM32MP23/25 reset descriptions used only by the register simulation. */

#ifndef RST_HOST_TARGET_H
#define RST_HOST_TARGET_H

/* Register blocks: E(block, size (last offset + 4)) */
#define RST_HOST_SFR_BLOCK_LIST(E) \
    E(RST_RCC__SFR, 0x08D8U)

#endif /* RST_HOST_TARGET_H */
