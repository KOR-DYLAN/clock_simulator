// SPDX-License-Identifier: BSD-3-Clause
/* Smallest program on top of the clock and reset drivers. */

#include <inttypes.h>
#include <stdio.h>

#include "ckc.h"
#include "rst.h"

int main(void)
{
    enum ckc_node_id clk = (enum ckc_node_id)0;
    enum rst_node_id rst = (enum rst_node_id)0;
    bool asserted;
    int64_t rate;
    int ret;

    ckc_init();

    ret = ckc_get_rate(clk, &rate);
    if (ret) {
        fprintf(stderr, "clock %d: error %d\n", (int)clk, ret);
        return 1;
    }
    printf("clock %d: %" PRId64 " Hz\n", (int)clk, rate);

    ret = rst_set_state(rst, false);
    if (!ret) {
        ret = rst_get_state(rst, &asserted);
    }
    if (ret) {
        fprintf(stderr, "reset %d: error %d\n", (int)rst, ret);
        return 1;
    }
    printf("reset %d: %s\n", (int)rst, asserted ? "asserted" : "deasserted");

    return 0;
}
