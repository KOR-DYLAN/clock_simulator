/* SPDX-License-Identifier: BSD-3-Clause */
/* SAMA7G5 reset nodes. */

#ifndef RST_NODE_H
#define RST_NODE_H

/*
 * The chip has no reset per peripheral, only these. All of them are asserted after a reset of the
 * chip. The reset of the processor and the NRST_OUT pin are commands and not nodes.
 */
enum rst_node_id {
    RST_INVALID_NODE_ID = -1,

    RST_DDR,
    RST_DDR_PHY,
    RST_USB1, /* USB PHYs */
    RST_USB2,
    RST_USB3,

    NUM_RST_NODE
};

#endif /* RST_NODE_H */
