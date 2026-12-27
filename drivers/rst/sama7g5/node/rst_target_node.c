// SPDX-License-Identifier: BSD-3-Clause
/* SAMA7G5 resets. */

#include "rst_node_table.h"
#include "rst_target_offset.h"

/* The data sheet does not state the level of the USB bits plainly: 1 is taken as reset. */
const struct rst_node rst_node_table[NUM_RST_NODE] = {
    RST_DECLARE_NODE(RST_DDR,     "ddr",     RST_RSTC__SFR, RSTC_GRSTR, 0, RST_SFR_RESET_TYPE0),
    RST_DECLARE_NODE(RST_DDR_PHY, "ddr_phy", RST_RSTC__SFR, RSTC_GRSTR, 2, RST_SFR_RESET_TYPE0),
    RST_DECLARE_NODE(RST_USB1,    "usb1",    RST_RSTC__SFR, RSTC_GRSTR, 4, RST_SFR_RESET_TYPE1),
    RST_DECLARE_NODE(RST_USB2,    "usb2",    RST_RSTC__SFR, RSTC_GRSTR, 5, RST_SFR_RESET_TYPE1),
    RST_DECLARE_NODE(RST_USB3,    "usb3",    RST_RSTC__SFR, RSTC_GRSTR, 6, RST_SFR_RESET_TYPE1),
};
