/* SPDX-License-Identifier: BSD-3-Clause */
/* STM32MP23/25 resets: id, name, register block, offset, bit, level that asserts the reset. */

#ifndef TEST_RST_SAMPLES_H
#define TEST_RST_SAMPLES_H

#define RST_SLOW_SAMPLE 8 /* RST_SDMMC1 */

static const struct rst_sample rst_samples[] = {
    { RST_DDRCP,     "ddrcp",     RCC__SFR, 0x04D4, 0,  1 },
    { RST_DDRCFG,    "ddrcfg",    RCC__SFR, 0x04E4, 0,  1 },
    { RST_OTFDEC1,   "otfdec1",   RCC__SFR, 0x0514, 8,  1 },
    { RST_DBG,       "dbg",       RCC__SFR, 0x0520, 12, 1 },
    { RST_GPIOA,     "gpioa",     RCC__SFR, 0x052C, 0,  1 },
    { RST_GPIOK,     "gpiok",     RCC__SFR, 0x0554, 0,  1 },
    { RST_USART2,    "usart2",    RCC__SFR, 0x0780, 0,  1 },
    { RST_SDMMC1DLL, "sdmmc1dll", RCC__SFR, 0x0830, 16, 1 },
    { RST_SDMMC1,    "sdmmc1",    RCC__SFR, 0x0830, 0,  1 },
    { RST_I3C4,      "i3c4",      RCC__SFR, 0x08D4, 0,  1 },
};

#endif /* TEST_RST_SAMPLES_H */
