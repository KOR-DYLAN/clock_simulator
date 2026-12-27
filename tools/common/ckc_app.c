// SPDX-License-Identifier: BSD-3-Clause

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#endif

#include "ckc_app.h"

#define CKC_APP_LIST_COLS     4U
#define CKC_APP_LIST_NAME_MAX 40U

/* Text begins with prefix; upper and lower case are the same. */
static int ckc_app_starts_with(const char *text, const char *prefix)
{
    size_t idx = 0;

    while (prefix[idx] != '\0' &&
           tolower((unsigned char)text[idx]) == tolower((unsigned char)prefix[idx])) {
        idx++;
    }

    return prefix[idx] == '\0';
}

int ckc_app_str_equal(const char *left, const char *right)
{
    return strlen(left) == strlen(right) && ckc_app_starts_with(left, right);
}

static const char *ckc_app_skip_space(const char *text)
{
    while (*text != '\0' && isspace((unsigned char)*text)) {
        text++;
    }

    return text;
}

static int64_t ckc_app_scale(double value, int64_t unit_hz)
{
    double product = value * (double)unit_hz;

    return product >= 0.0 ? (int64_t)(product + 0.5) : (int64_t)(product - 0.5);
}

/* Full unit word: "ghz", "mhz", "khz" or "hz", then only trailing spaces. */
static int ckc_app_match_unit(const char *text, const char *unit, int64_t unit_hz, double value,
                              int64_t *rate)
{
    if (!ckc_app_starts_with(text, unit) || *ckc_app_skip_space(&text[strlen(unit)]) != '\0') {
        return 0;
    }

    *rate = ckc_app_scale(value, unit_hz);

    return 1;
}

/* Short unit: "g", "m" or "k", optionally followed by "h" and "hz". */
static int ckc_app_match_short_unit(const char *text, char letter, int64_t unit_hz, double value,
                                    int64_t *rate)
{
    const char unit[] = { letter, 'h', 'z', '\0' };
    size_t len = 0;

    while (unit[len] != '\0' && tolower((unsigned char)text[len]) == unit[len]) {
        len++;
    }
    if (*ckc_app_skip_space(&text[len]) != '\0') {
        return 0;
    }

    *rate = ckc_app_scale(value, unit_hz);

    return 1;
}

uint32_t ckc_app_num_nodes(void)
{
    uint32_t num_nodes;

    return ckc_get_num_nodes(&num_nodes) ? 0 : num_nodes;
}

/* Decimal, octal or hexadecimal number below limit; text starts with a digit. */
static int ckc_app_parse_index(const char *text, uint32_t limit, uint32_t *index)
{
    long long value;
    char *end;

    errno = 0;
    value = strtoll(text, &end, 0);
    if (errno != 0 || end == text || *end != '\0' || value < 0 || value >= (long long)limit) {
        return 0;
    }

    *index = (uint32_t)value;

    return 1;
}

int ckc_app_lookup_node(const char *text, enum ckc_node_id *node_id)
{
    uint32_t num_nodes = ckc_app_num_nodes();
    const char *name;
    uint32_t id;

    if (!text || text[0] == '\0') {
        return -EINVAL;
    }

    if (text[0] >= '0' && text[0] <= '9') {
        if (!ckc_app_parse_index(text, num_nodes, &id)) {
            return -ENOENT;
        }
        *node_id = (enum ckc_node_id)id;
        return 0;
    }

    for (id = 0; id < num_nodes; id++) {
        name = ckc_get_name((enum ckc_node_id)id);
        if (name && ckc_app_str_equal(name, text)) {
            *node_id = (enum ckc_node_id)id;
            return 0;
        }
    }

    return -ENOENT;
}

int ckc_app_lookup_sfr_block(const char *text, enum ckc_sfr_block_id *block_id)
{
    struct ckc_tool_sfr_block_info info;
    uint32_t block;

    if (!text || text[0] == '\0') {
        return -EINVAL;
    }

    if (text[0] >= '0' && text[0] <= '9') {
        if (!ckc_app_parse_index(text, CKC_NUM_SFR_BLOCKS, &block)) {
            return -ERANGE;
        }
        *block_id = (enum ckc_sfr_block_id)block;
        return 0;
    }

    for (block = 0; block < CKC_NUM_SFR_BLOCKS; block++) {
        if (ckc_get_sfr_block_info((enum ckc_sfr_block_id)block, &info)) {
            continue;
        }
        if ((info.alias && ckc_app_str_equal(info.alias, text)) ||
            (info.reg_map_name && ckc_app_str_equal(info.reg_map_name, text))) {
            *block_id = (enum ckc_sfr_block_id)block;
            return 0;
        }
    }

    return -ERANGE;
}

const char *ckc_app_sfr_block_title(enum ckc_sfr_block_id block_id)
{
    struct ckc_tool_sfr_block_info info;

    return !ckc_get_sfr_block_info(block_id, &info) ? info.title : NULL;
}

const char *ckc_app_sfr_block_reg_map_name(enum ckc_sfr_block_id block_id)
{
    struct ckc_tool_sfr_block_info info;

    return !ckc_get_sfr_block_info(block_id, &info) ? info.reg_map_name : NULL;
}

int ckc_app_lookup_mmio_path(const char *text, enum ckc_mmio_path *path)
{
    struct ckc_tool_mmio_path_info info;
    uint32_t idx;

    for (idx = 0; idx < CKC_NUM_MMIO_PATH; idx++) {
        if (ckc_get_mmio_path_info((enum ckc_mmio_path)idx, &info)) {
            continue;
        }
        if ((info.name && ckc_app_str_equal(info.name, text)) ||
            (info.alias && ckc_app_str_equal(info.alias, text))) {
            *path = (enum ckc_mmio_path)idx;
            return 0;
        }
    }

    return -ERANGE;
}

const char *ckc_app_mmio_path_name(enum ckc_mmio_path path)
{
    struct ckc_tool_mmio_path_info info;

    return (!ckc_get_mmio_path_info(path, &info) && info.name) ? info.name : "-";
}

int ckc_app_parse_rate(const char *text, int64_t *rate)
{
    const char *unit;
    double value;
    char *end;

    if (!text || text[0] == '\0') {
        return -EINVAL;
    }

    errno = 0;
    value = strtod(text, &end);
    if (errno != 0 || end == text) {
        return -EINVAL;
    }

    unit = ckc_app_skip_space(end);
    if (*unit == '\0') {
        *rate = (int64_t)value;
        return 0;
    }

    if (ckc_app_match_unit(unit, "ghz", 1000000000LL, value, rate) ||
        ckc_app_match_unit(unit, "mhz", 1000000LL, value, rate) ||
        ckc_app_match_unit(unit, "khz", 1000LL, value, rate) ||
        ckc_app_match_unit(unit, "hz", 1LL, value, rate) ||
        ckc_app_match_short_unit(unit, 'g', 1000000000LL, value, rate) ||
        ckc_app_match_short_unit(unit, 'm', 1000000LL, value, rate) ||
        ckc_app_match_short_unit(unit, 'k', 1000LL, value, rate)) {
        return 0;
    }

    return -EINVAL;
}

void ckc_app_print_clock_list(void)
{
    uint32_t num_nodes = ckc_app_num_nodes();
    const char *name;
    uint32_t id_width = 0;
    uint32_t name_width = 1;
    uint32_t col = 0;
    uint32_t len;
    uint32_t n;
    uint32_t id;

    for (n = num_nodes;; n /= 10) {
        id_width++;
        if (n < 10) {
            break;
        }
    }

    for (id = 0; id < num_nodes; id++) {
        name = ckc_get_name((enum ckc_node_id)id);
        len = name ? (uint32_t)strlen(name) : 0;
        if (len > name_width && len <= CKC_APP_LIST_NAME_MAX) {
            name_width = len;
        }
    }

    printf("clock id list (%u):\r\n", (unsigned)num_nodes);

    for (id = 0; id < num_nodes; id++) {
        name = ckc_get_name((enum ckc_node_id)id);
        printf("[%*u] %-*.*s", (int)id_width, (unsigned)id, (int)name_width, (int)name_width,
               name ? name : "-");

        col++;
        if (col >= CKC_APP_LIST_COLS) {
            printf("\r\n");
            col = 0;
        } else {
            printf(", ");
        }
    }

    if (col != 0) {
        printf("\r\n");
    }
}

/* Flushed at once, so the text keeps its place among other output of the program. */
static void ckc_app_log_puts(const char *str)
{
    fputs(str, stdout);
    fflush(stdout);
}

void ckc_app_init(void)
{
#if defined(_WIN32)
    /* The tools write "\r\n" themselves; text mode would turn it into "\r\r\n". */
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    ckc_set_log_hook(ckc_app_log_puts);
}
