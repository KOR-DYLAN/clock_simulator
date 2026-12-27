// SPDX-License-Identifier: BSD-3-Clause
/* JSON texts and rates that ckc-summary reads. */

#include <errno.h>
#include <string.h>

#include "ckc_app.h"
#include "summary_json.h"
#include "test.h"

#define ARRAY_LEN(array) ((uint32_t)(sizeof(array) / sizeof((array)[0])))

static void test_syntax(void)
{
    static const char *const good[] = {
        "{}",
        " { \"a\" : 1 , \"b\" : [ ] }\n",
        "{\"a\":[1,-2,0x1f,1.5e3,true,false,null,\"x\",{\"b\":{}}]}",
        "{\"a\":\"} ] , \\\" \\u00e9 \\n\"}",
    };
    static const char *const bad[] = {
        "",           "[]",          "{",         "{\"a\"}",      "{\"a\":}",       "{\"a\":1",
        "{\"a\":1,}", "{,\"a\":1}",  "{\"a\":1 2}", "{\"a\":2x}", "{\"a\":[1}",     "{\"a\":\"x}",
        "{} x",       "{\"a\":[1,]}", "{a:1}",    "{\"a\":\"\\x\"}", "{\"a\" 1}",
        "{\"a\":[[[[[[[[[[[[[[[[[[1]]]]]]]]]]]]]]]]]]}",
    };
    struct summary_json json;
    uint32_t i;

    for (i = 0; i < ARRAY_LEN(good); i++) {
        CHECK_EQ(summary_json_init(&json, good[i]), 0);
    }
    for (i = 0; i < ARRAY_LEN(bad); i++) {
        CHECK_EQ(summary_json_init(&json, bad[i]), -EINVAL);
    }
}

static void test_values(void)
{
    static const char text[] = "{\"x\": {\"n\": 5}, \"n\": \"0x1d80\", \"big\": 4294967296,\n"
                               "\"part\": 1.5, \"flag\": true, \"text\": \"a\\\"b\"}";
    struct summary_json json;
    int64_t num = 0;
    bool flag = false;
    char buf[8];

    CHECK_EQ(summary_json_init(&json, text), 0);

    /* only keys of the outermost object are found */
    CHECK_EQ(summary_json_find(&json, "n"), 1);
    CHECK_EQ(summary_json_read_number(&json, 0, UINT32_MAX, &num), 0);
    CHECK_EQ(num, 0x1d80);
    CHECK_EQ(summary_json_find(&json, "none"), 0);

    CHECK_EQ(summary_json_find(&json, "big"), 1);
    CHECK_EQ(summary_json_read_number(&json, 0, UINT32_MAX, &num), -ERANGE);
    CHECK_EQ(summary_json_find(&json, "part"), 1);
    CHECK_EQ(summary_json_read_number(&json, 0, UINT32_MAX, &num), -EINVAL);
    CHECK_EQ(summary_json_find(&json, "flag"), 1);
    CHECK_EQ(summary_json_read_bool(&json, &flag), 0);
    CHECK_EQ(flag, true);

    CHECK_EQ(summary_json_find(&json, "text"), 1);
    CHECK_EQ(summary_json_read_string(&json, buf, 4), 0);
    CHECK_EQ(strcmp(buf, "a\"b"), 0);
    CHECK_EQ(summary_json_find(&json, "text"), 1);
    CHECK_EQ(summary_json_read_string(&json, buf, 3), -EINVAL);
}

static void test_rates(void)
{
    static const struct {
        const char *text;
        int64_t rate; /* -1 when the text is no rate */
    } rates[] = {
        { "32768", 32768 },        { "48M", 48000000 },    { "48 MHz", 48000000 },
        { "1.5ghz", 1500000000 },  { "12.5 kH", 12500 },   { "7 Hz ", 7 },
        { "0.0329MHz", 32900 },    { "", -1 },             { "MHz", -1 },
        { "5x", -1 },              { "5 MHz x", -1 },      { "nan", -1 },
        { "inf", -1 },             { "1e30", -1 },         { "1e9 GHz", -1 },
    };
    int64_t rate;
    uint32_t i;

    for (i = 0; i < ARRAY_LEN(rates); i++) {
        rate = -1;
        CHECK_EQ(ckc_app_parse_rate(rates[i].text, &rate), rates[i].rate < 0 ? -EINVAL : 0);
        CHECK_EQ(rate, rates[i].rate);
    }
}

int main(void)
{
    test_syntax();
    test_values();
    test_rates();

    return test_result();
}
