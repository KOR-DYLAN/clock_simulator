// SPDX-License-Identifier: BSD-3-Clause
/* What the shared library tells about a node has to be what the node takes. */

#include <stdbool.h>

#include "clk_sim.h"
#include "test.h"

#define MAX_PARAMS 32U

CLK_SIM_EXPORT const clk_sim_api_t *clk_sim_test_get_api(void);

static const clk_sim_api_t *api;

static void check(const clk_sim_node_info_t *info, const char *what, int64_t actual,
                  int64_t expected)
{
    if (actual != expected) {
        printf("%s: %s is %lld, expected %lld\n", info->name, what, (long long)actual,
               (long long)expected);
        test_failures++;
    }
}

/* Some divisors only; no divider refuses all of them. */
static bool takes_divisor(uint32_t id)
{
    bool takes = false;
    uint32_t bits;

    for (bits = 0; bits < 16U && !takes; bits++) {
        takes = api->div_set_value(id, (1U << bits) - 1U) == CLK_SIM_OK;
    }
    return takes;
}

/* After a reset a divider may hold a value that stops its clock. It is a divider all the same. */
static void test_divider(uint32_t id, const clk_sim_node_info_t *info)
{
    uint32_t value = 0;

    api->reset();
    check(info, "a divider", (info->caps & CLK_SIM_CAP_DIV) != 0U, takes_divisor(id));
    if ((info->caps & CLK_SIM_CAP_DIV) != 0U) {
        check(info, "div_get_value()", api->div_get_value(id, &value), CLK_SIM_OK);
    }
}

static void test_pll(uint32_t id, const clk_sim_node_info_t *info)
{
    int64_t values[MAX_PARAMS] = { 0 };
    clk_sim_rate_req_t req = { .rate = 1000000000 };
    uint32_t count = MAX_PARAMS;
    uint32_t settle = 0;
    int64_t min = -1;
    int64_t max = -1;
    bool is_fixed;
    int32_t range;

    api->reset();
    is_fixed = api->determine_rate(id, CLK_SIM_RATE_F_AUTO, &req) == CLK_SIM_NODE;
    range = api->get_rate_range(id, &min, &max);
    check(info, "get_num_params()", api->get_num_params(id, &count), CLK_SIM_OK);
    check(info, "a PLL with parameters", count > 0U && count <= MAX_PARAMS, !is_fixed);
    if (is_fixed) {
        check(info, "get_rate_range()", range, CLK_SIM_NODE);
        check(info, "the lowest rate", min, 0);
        check(info, "the highest rate", max, 0);
        check(info, "get_params()", api->get_params(id, values, MAX_PARAMS), CLK_SIM_NODE);
        check(info, "set_params()", api->set_params(id, values, MAX_PARAMS), CLK_SIM_NODE);
    } else {
        check(info, "get_rate_range()", range, CLK_SIM_OK);
        check(info, "get_params()", api->get_params(id, values, count), CLK_SIM_OK);
        check(info, "set_params() without this control",
              api->set_params(id, values, count) == CLK_SIM_NODE, false);
    }

    /* a PLL needs time to lock, whoever sets it */
    check(info, "get_settle_time()", api->get_settle_time(id, &settle), CLK_SIM_OK);
    check(info, "a settle time of a PLL", settle > 1U, true);
}

int main(void)
{
    const uint32_t known =
        CLK_SIM_CAP_RATE | CLK_SIM_CAP_PARENT | CLK_SIM_CAP_DIV | CLK_SIM_CAP_ENABLE;
    clk_sim_node_info_t info;
    uint32_t num_plls = 0;
    uint32_t count = 0;
    uint32_t id;

    api = clk_sim_test_get_api();
    api->init();
    CHECK_EQ(api->get_num_nodes(&count), CLK_SIM_OK);
    for (id = 0; id < count; id++) {
        if (api->get_node_info(id, &info) != CLK_SIM_OK || info.name == NULL || info.is_reserved) {
            continue;
        }
        check(&info, "unknown controls", info.caps & ~known, 0);
        test_divider(id, &info);
        if ((info.caps & CLK_SIM_CAP_RATE) != 0U && info.num_parents != 0U) {
            num_plls++;
            test_pll(id, &info);
        }
    }
    CHECK_EQ(num_plls > 0U, true);

    return test_result();
}
