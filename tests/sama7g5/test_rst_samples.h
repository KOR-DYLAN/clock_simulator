/* SPDX-License-Identifier: BSD-3-Clause */
/* SAMA7G5 resets: id, name, register block, offset, bit, level that asserts the reset. */

#ifndef TEST_RST_SAMPLES_H
#define TEST_RST_SAMPLES_H

static const struct rst_sample rst_samples[] = {
    { RST_DDR,     "ddr",     RST_RSTC__SFR, 0x00E4, 0, 0 },
    { RST_DDR_PHY, "ddr_phy", RST_RSTC__SFR, 0x00E4, 2, 0 },
    { RST_USB1,    "usb1",    RST_RSTC__SFR, 0x00E4, 4, 1 },
    { RST_USB2,    "usb2",    RST_RSTC__SFR, 0x00E4, 5, 1 },
    { RST_USB3,    "usb3",    RST_RSTC__SFR, 0x00E4, 6, 1 },
};

#endif /* TEST_RST_SAMPLES_H */
