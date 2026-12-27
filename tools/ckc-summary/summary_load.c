// SPDX-License-Identifier: BSD-3-Clause
/* Load a binary register dump or a JSON clock configuration into the simulated MMIO. */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "summary.h"

#define SUMMARY_FILE_MAX (1024U * 1024U)
#define SUMMARY_STR_MAX  4096U

#define SUMMARY_PLL_FIELDS_MAX 16U

/* A key of "pll" that names a field of the PLL configuration */
struct summary_pll_field {
    char name[24];
    int64_t value;
};

struct summary_clock_entry {
    enum ckc_node_id id;
    bool has_node;

    bool has_rate;
    int64_t rate;
    bool has_enable;
    bool enable;

    bool has_parent;
    enum ckc_node_id parent_id;
    bool has_mux;
    uint32_t mux;
    bool has_div;
    uint32_t div;

    bool has_pll;
    bool pll_has_rate;
    int64_t pll_rate;
    uint32_t num_pll_fields;
    struct summary_pll_field pll_fields[SUMMARY_PLL_FIELDS_MAX];
};

static const char *summary_name(enum ckc_node_id node_id)
{
    const char *name = ckc_get_name(node_id);

    return name ? name : "(null)";
}

static int summary_get_info(enum ckc_node_id node_id, struct ckc_tool_node_info *info)
{
    return !ckc_get_node_info(node_id, info);
}

static int summary_is_source(const struct ckc_tool_node_info *info)
{
    return info->kind == CKC_TOOL_KIND_FIXED || info->kind == CKC_TOOL_KIND_EXTERNAL;
}

static void summary_skip_space(const char **text)
{
    while (**text != '\0' && isspace((unsigned char)**text)) {
        (*text)++;
    }
}

int summary_path_is_json(const char *path)
{
    size_t len = strlen(path);

    return len < SUMMARY_STR_MAX && len >= 5 && ckc_app_str_equal(&path[len - 5], ".json");
}

static int summary_read_file(const char *path, char **buf, size_t *size)
{
    int ret = -ENOENT;
    long file_size;
    char *data;
    FILE *fp;

    fp = fopen(path, "rb");
    if (!fp) {
        printf("error: cannot open '%s'\r\n", path);
        return -ENOENT;
    }

    if (fseek(fp, 0, SEEK_END)) {
        printf("error: cannot seek '%s'\r\n", path);
        goto out_close;
    }

    file_size = ftell(fp);
    if (file_size < 0 || (unsigned long)file_size > (unsigned long)SUMMARY_FILE_MAX) {
        printf("error: file too large '%s'\r\n", path);
        ret = -ERANGE;
        goto out_close;
    }

    if (fseek(fp, 0, SEEK_SET)) {
        printf("error: cannot rewind '%s'\r\n", path);
        goto out_close;
    }

    data = malloc((size_t)file_size + 1);
    if (!data) {
        ret = -EPERM;
        goto out_close;
    }

    if (fread(data, 1, (size_t)file_size, fp) != (size_t)file_size) {
        printf("error: short read '%s'\r\n", path);
        free(data);
        goto out_close;
    }

    data[file_size] = '\0';
    *buf = data;
    *size = (size_t)file_size;
    ret = 0;

out_close:
    fclose(fp);

    return ret;
}

int summary_load_bin(const char *path, enum ckc_sfr_block_id block_id)
{
    char *data = NULL;
    size_t size = 0;
    uint32_t region_size = 0;
    int ret;

    ret = summary_read_file(path, &data, &size);
    if (ret) {
        return ret;
    }

    ret = ckc_get_sfr_size(block_id, &region_size);
    if (ret == -ENXIO) {
        printf("error: no MMIO base for subsystem\r\n");
    }
    if (ret) {
        goto out_free;
    }

    if (size > (size_t)region_size) {
        printf("error: bin size %u exceeds subsystem region %u\r\n", (unsigned)size,
               (unsigned)region_size);
        ret = -ERANGE;
        goto out_free;
    }

    ret = ckc_load_sfr_image(block_id, (const uint8_t *)data, (uint32_t)size);
    if (!ret) {
        printf("loaded %u bytes into subsystem MMIO\r\n", (unsigned)size);
    }

out_free:
    free(data);

    return ret;
}

/* Position of the ':' after the first "key" in text. */
static const char *summary_find_key(const char *text, const char *key)
{
    size_t key_len = strlen(key);
    const char *cursor;
    const char *match = NULL;

    for (cursor = text; *cursor != '\0' && !match; cursor++) {
        if (*cursor == '"' && !strncmp(cursor + 1, key, key_len) && cursor[key_len + 1] == '"') {
            match = strchr(cursor + key_len + 2, ':');
            if (!match) {
                break;
            }
        }
    }

    return match;
}

static int summary_parse_string(const char **text, char *buf, size_t buf_len)
{
    const char *p = *text;
    size_t len = 0;
    int ok = 0;

    summary_skip_space(&p);
    if (*p == '"') {
        p++;
        while (*p != '\0' && *p != '"' && (len + 1) < buf_len) {
            buf[len++] = *p;
            p++;
        }
        if (*p == '"') {
            buf[len] = '\0';
            *text = p + 1;
            ok = 1;
        }
    }

    return ok;
}

static int summary_parse_number(const char **text, int64_t *value)
{
    char *end = NULL;
    long long num;
    int ok = 0;

    summary_skip_space(text);
    num = strtoll(*text, &end, 0);
    if (end != *text) {
        *value = (int64_t)num;
        *text = end;
        ok = 1;
    }

    return ok;
}

/* A number, or a string holding a number (e.g. "0x1d80"). */
static int summary_parse_uint(const char **text, uint32_t *value)
{
    char str_buf[32];
    char *end = NULL;
    unsigned long long uval;
    int64_t num;
    int ok = 0;

    summary_skip_space(text);
    if (**text == '"') {
        if (summary_parse_string(text, str_buf, sizeof(str_buf))) {
            uval = strtoull(str_buf, &end, 0);
            if (end != str_buf && *end == '\0') {
                *value = (uint32_t)uval;
                ok = 1;
            }
        }
    } else if (summary_parse_number(text, &num)) {
        *value = (uint32_t)num;
        ok = 1;
    }

    return ok;
}

static int summary_parse_bool(const char **text, bool *value)
{
    int ok = 0;

    summary_skip_space(text);
    if (!strncmp(*text, "true", 4)) {
        *value = true;
        *text += 4;
        ok = 1;
    } else if (!strncmp(*text, "false", 5)) {
        *value = false;
        *text += 5;
        ok = 1;
    }

    return ok;
}

static int summary_apply_register(enum ckc_sfr_block_id block_id, uint32_t offset, uint32_t value)
{
    uint32_t region_size = 0;
    int ret = ckc_get_sfr_size(block_id, &region_size);

    if (ret) {
        return ret;
    }

    if ((offset + 4) > region_size) {
        printf("error: register offset 0x%x out of range\r\n", (unsigned)offset);
        return -ERANGE;
    }

    return ckc_write_sfr(block_id, offset, value);
}

/*
 * "registers": [ { "offset": ..., "value": ... }, ... ]; the value of an unknown key is skipped
 * character by character.
 */
static int summary_apply_registers(const char *text, enum ckc_sfr_block_id block_id)
{
    const char *cursor = summary_find_key(text, "registers");
    char key[16];
    uint32_t offset = 0;
    uint32_t value = 0;
    int has_offset = 0;
    int has_value = 0;
    int ret = 0;

    if (!cursor) {
        return 0;
    }

    cursor = strchr(cursor, '[');
    if (!cursor) {
        printf("error: malformed registers array\r\n");
        return -EINVAL;
    }

    while (!ret && *cursor != '\0' && *cursor != ']') {
        if (*cursor == '{') {
            has_offset = 0;
            has_value = 0;
            cursor++;
        } else if (*cursor == '}') {
            if (!has_offset || !has_value) {
                printf("error: register entry missing offset/value\r\n");
                ret = -EINVAL;
            } else {
                ret = summary_apply_register(block_id, offset, value);
            }
            cursor++;
        } else if (*cursor == '"') {
            if (!summary_parse_string(&cursor, key, sizeof(key))) {
                ret = -EINVAL;
                continue;
            }
            summary_skip_space(&cursor);
            if (*cursor != ':') {
                ret = -EINVAL;
                continue;
            }
            cursor++;
            if (ckc_app_str_equal(key, "offset")) {
                has_offset = summary_parse_uint(&cursor, &offset);
                ret = has_offset ? 0 : -EINVAL;
            } else if (ckc_app_str_equal(key, "value")) {
                has_value = summary_parse_uint(&cursor, &value);
                ret = has_value ? 0 : -EINVAL;
            }
        } else {
            cursor++;
        }
    }

    return ret;
}

/* A number, a string that holds one, or a bool */
static int summary_parse_value(const char **text, int64_t *value)
{
    uint32_t uval;
    bool bval;

    summary_skip_space(text);
    if (**text == '"') {
        if (!summary_parse_uint(text, &uval)) {
            return 0;
        }
        *value = (int64_t)uval;
        return 1;
    }
    if (summary_parse_bool(text, &bval)) {
        *value = bval ? 1 : 0;
        return 1;
    }

    return summary_parse_number(text, value);
}

/* Returns 0 when the PLL object must not be parsed further. */
static int summary_parse_pll_key(const char **cursor, const char *key,
                                 struct summary_clock_entry *entry)
{
    struct summary_pll_field *field;
    char str_buf[96];
    bool bval;
    int ok;

    if (ckc_app_str_equal(key, "enable")) {
        ok = summary_parse_bool(cursor, &bval);
        if (ok) {
            entry->enable = bval;
            entry->has_enable = true;
        }
        return ok;
    }

    if (ckc_app_str_equal(key, "rate")) {
        ok = **cursor == '"' ? summary_parse_string(cursor, str_buf, sizeof(str_buf)) &&
                                   !ckc_app_parse_rate(str_buf, &entry->pll_rate)
                             : summary_parse_number(cursor, &entry->pll_rate);
        if (ok) {
            entry->pll_has_rate = true;
        }
        return ok;
    }

    if (entry->num_pll_fields == SUMMARY_PLL_FIELDS_MAX) {
        return 0;
    }
    field = &entry->pll_fields[entry->num_pll_fields];
    snprintf(field->name, sizeof(field->name), "%s", key);
    ok = summary_parse_value(cursor, &field->value);
    if (ok) {
        entry->num_pll_fields++;
    }

    return ok;
}

/* Body of "pll": { ... }; cursor points just after the opening brace. */
static const char *summary_parse_pll_object(const char *cursor, struct summary_clock_entry *entry)
{
    char key[24];
    int32_t depth = 1;

    entry->has_pll = true;

    while (*cursor != '\0' && depth > 0) {
        summary_skip_space(&cursor);
        if (*cursor == '\0') {
            break;
        }

        if (*cursor == '{') {
            depth++;
            cursor++;
        } else if (*cursor == '}') {
            depth--;
            cursor++;
        } else if (*cursor == '"') {
            if (!summary_parse_string(&cursor, key, sizeof(key))) {
                break;
            }
            summary_skip_space(&cursor);
            if (*cursor != ':') {
                break;
            }
            cursor++;
            summary_skip_space(&cursor);
            if (!summary_parse_pll_key(&cursor, key, entry)) {
                break;
            }
        } else {
            cursor++;
        }
    }

    return cursor;
}

static int summary_clock_in_subsystem(enum ckc_node_id node_id, enum ckc_sfr_block_id block_id)
{
    struct ckc_tool_node_info info;

    return summary_get_info(node_id, &info) &&
           (summary_is_source(&info) || info.block_id == block_id);
}

static int summary_set_source_rate(enum ckc_node_id node_id, int64_t rate)
{
    struct ckc_tool_node_info info;

    if (!summary_get_info(node_id, &info)) {
        return -ENOENT;
    }

    if (info.kind == CKC_TOOL_KIND_FIXED) {
        printf("error: %s is fixed and cannot be configured at runtime\r\n", summary_name(node_id));
        return -ENOENT;
    }

    return info.kind == CKC_TOOL_KIND_EXTERNAL ? ckc_set_rate(node_id, rate, 0) : -ENOENT;
}

/* Write the fields given in the file over those of config. */
static int summary_merge_pll_fields(const struct ckc_tool_pll_format *format,
                                    const struct summary_clock_entry *entry,
                                    union ckc_pll_config *config)
{
    const struct ckc_tool_pll_field *field;
    int64_t value;
    uint32_t i;
    uint32_t j;

    for (i = 0; i < entry->num_pll_fields; i++) {
        for (j = 0; j < format->num_fields; j++) {
            if (!strcmp(format->fields[j].name, entry->pll_fields[i].name)) {
                break;
            }
        }
        if (j == format->num_fields) {
            printf("error: %s has no pll field '%s'\r\n", summary_name(entry->id),
                   entry->pll_fields[i].name);
            return -EINVAL;
        }

        field = &format->fields[j];
        value = entry->pll_fields[i].value;
        if (value < field->min || value > field->max) {
            printf("error: %s: pll field '%s' is out of range\r\n", summary_name(entry->id),
                   field->name);
            return -ERANGE;
        }
        ckc_tool_pll_store_field(config, field, value);
    }

    return 0;
}

static int summary_apply_pll_fields(const struct summary_clock_entry *entry)
{
    struct ckc_tool_node_info info;
    union ckc_pll_config config;
    bool has_cfg;
    int ret = 0;

    has_cfg = entry->num_pll_fields > 0;

    if (!has_cfg && !entry->pll_has_rate) {
        return 0;
    }

    if (!summary_get_info(entry->id, &info) || info.kind != CKC_TOOL_KIND_PLL) {
        printf("error: pll block on non-pll node '%s'\r\n", summary_name(entry->id));
        return -ENOENT;
    }

    if (has_cfg) {
        memset(&config, 0, sizeof(config));
        if (ckc_pll_get_config(entry->id, &config)) {
            ret = -ENOENT;
        } else {
            ret = summary_merge_pll_fields(info.pll_format, entry, &config);
            if (ret) {
                return ret;
            }
            ret = ckc_pll_set_config(entry->id, &config);
            if (ret) {
                printf("error: ckc_pll_set_config(%s) failed (%d)\r\n", summary_name(entry->id),
                       ret);
            }
        }
    }

    if (!ret && entry->pll_has_rate) {
        ret = ckc_set_rate(entry->id, entry->pll_rate, 0);
        if (ret) {
            printf("error: ckc_set_rate(%s) failed (%d)\r\n", summary_name(entry->id), ret);
        }
    }

    return ret;
}

/* PLL fields, parent, mux, rate, divider, then enable; stops at the first failure. */
static int summary_apply_clock_entry(const struct summary_clock_entry *entry)
{
    struct ckc_tool_node_info info;
    int ret = 0;

    if (entry->has_pll) {
        ret = summary_apply_pll_fields(entry);
    }

    if (!ret && entry->has_parent) {
        ret = ckc_set_parent(entry->id, entry->parent_id);
        if (ret) {
            printf("error: ckc_set_parent(%s) failed (%d)\r\n", summary_name(entry->id), ret);
        }
    }

    if (!ret && entry->has_mux) {
        ret = ckc_mux_set_value(entry->id, entry->mux);
        if (ret) {
            printf("error: ckc_mux_set_value(%s) failed (%d)\r\n", summary_name(entry->id), ret);
        }
    }

    if (!ret && entry->has_rate) {
        if (summary_get_info(entry->id, &info) && summary_is_source(&info)) {
            ret = summary_set_source_rate(entry->id, entry->rate);
        } else {
            ret = ckc_set_rate(entry->id, entry->rate, 0);
        }
        if (ret) {
            printf("error: ckc_set_rate(%s) failed (%d)\r\n", summary_name(entry->id), ret);
        }
    }

    if (!ret && entry->has_div) {
        if (entry->div == 0) {
            printf("error: div must be >= 1 for %s\r\n", summary_name(entry->id));
            ret = -ERANGE;
        } else {
            ret = ckc_div_set_value(entry->id, entry->div - 1);
            if (ret) {
                printf("error: ckc_div_set_value(%s) failed (%d)\r\n", summary_name(entry->id),
                       ret);
            }
        }
    }

    if (!ret && entry->has_enable) {
        ret = ckc_set_enable(entry->id, entry->enable);
        if (ret) {
            printf("error: ckc_set_enable(%s) failed (%d)\r\n", summary_name(entry->id), ret);
        }
    }

    return ret;
}

static int summary_parse_node_ref(const char **cursor, const char *what, enum ckc_node_id *node_id)
{
    char node_buf[96];

    if (!summary_parse_string(cursor, node_buf, sizeof(node_buf))) {
        return -EINVAL;
    }

    if (ckc_app_lookup_node(node_buf, node_id)) {
        printf("error: unknown %s '%s'\r\n", what, node_buf);
        return -ENOENT;
    }

    return 0;
}

/* The value of an unknown key is left to the caller, which skips it character by character. */
static int summary_parse_clock_key(const char **cursor, const char *key,
                                   struct summary_clock_entry *entry)
{
    char rate_buf[96];
    int ret = 0;

    if (ckc_app_str_equal(key, "node")) {
        ret = summary_parse_node_ref(cursor, "clock", &entry->id);
        if (!ret) {
            entry->has_node = true;
        }
    } else if (ckc_app_str_equal(key, "parent")) {
        ret = summary_parse_node_ref(cursor, "parent", &entry->parent_id);
        if (!ret) {
            entry->has_parent = true;
        }
    } else if (ckc_app_str_equal(key, "rate") && **cursor == '"') {
        if (!summary_parse_string(cursor, rate_buf, sizeof(rate_buf))) {
            ret = -EINVAL;
        } else if (ckc_app_parse_rate(rate_buf, &entry->rate)) {
            printf("error: invalid rate '%s'\r\n", rate_buf);
            ret = -EINVAL;
        } else {
            entry->has_rate = true;
        }
    } else if (ckc_app_str_equal(key, "rate")) {
        entry->has_rate = summary_parse_number(cursor, &entry->rate);
        ret = entry->has_rate ? 0 : -EINVAL;
    } else if (ckc_app_str_equal(key, "mux")) {
        entry->has_mux = summary_parse_uint(cursor, &entry->mux);
        ret = entry->has_mux ? 0 : -EINVAL;
    } else if (ckc_app_str_equal(key, "div")) {
        entry->has_div = summary_parse_uint(cursor, &entry->div);
        ret = entry->has_div ? 0 : -EINVAL;
    } else if (ckc_app_str_equal(key, "enable")) {
        entry->has_enable = summary_parse_bool(cursor, &entry->enable);
        ret = entry->has_enable ? 0 : -EINVAL;
    } else if (ckc_app_str_equal(key, "pll")) {
        if (**cursor != '{') {
            printf("error: pll must be an object\r\n");
            ret = -EINVAL;
        } else {
            *cursor = summary_parse_pll_object(*cursor + 1, entry);
        }
    }

    return ret;
}

static void summary_reset_entry(struct summary_clock_entry *entry)
{
    memset(entry, 0, sizeof(*entry));
    entry->enable = true;
}

/* "clocks": [ { "node": ..., ... }, ... ]; each entry is applied when its object closes. */
static int summary_apply_clocks(const char *text, enum ckc_sfr_block_id block_id)
{
    const char *cursor = summary_find_key(text, "clocks");
    struct summary_clock_entry entry;
    char key[24];
    int ret = 0;

    if (!cursor) {
        return 0;
    }

    cursor = strchr(cursor, '[');
    if (!cursor) {
        printf("error: malformed clocks array\r\n");
        return -EINVAL;
    }

    summary_reset_entry(&entry);

    while (!ret && *cursor != '\0' && *cursor != ']') {
        if (*cursor == '{') {
            summary_reset_entry(&entry);
            cursor++;
        } else if (*cursor == '}') {
            if (!entry.has_node) {
                printf("error: clock entry missing node\r\n");
                ret = -EINVAL;
            } else if (!summary_clock_in_subsystem(entry.id, block_id)) {
                printf("error: node '%s' is not in target subsystem\r\n", summary_name(entry.id));
                ret = -ENOENT;
            } else {
                ret = summary_apply_clock_entry(&entry);
            }
            cursor++;
        } else if (*cursor == '"') {
            if (!summary_parse_string(&cursor, key, sizeof(key))) {
                ret = -EINVAL;
                continue;
            }
            summary_skip_space(&cursor);
            if (*cursor != ':') {
                ret = -EINVAL;
                continue;
            }
            cursor++;
            summary_skip_space(&cursor);
            ret = summary_parse_clock_key(&cursor, key, &entry);
        } else {
            cursor++;
        }
    }

    return ret;
}

static int summary_parse_subsystem(const char *text, enum ckc_sfr_block_id *block_id)
{
    const char *cursor = summary_find_key(text, "subsystem");
    char subsys[32];
    int ret = -EINVAL;

    if (!cursor) {
        printf("error: json missing required subsystem field\r\n");
        return -EINVAL;
    }

    cursor++;
    if (!summary_parse_string(&cursor, subsys, sizeof(subsys))) {
        printf("error: malformed subsystem field\r\n");
    } else if (subsys[0] == '\0') {
        printf("error: json subsystem must not be empty\r\n");
    } else if (ckc_app_lookup_sfr_block(subsys, block_id)) {
        printf("error: json subsystem '%s' is unknown\r\n", subsys);
    } else {
        ret = 0;
    }

    return ret;
}

int summary_load_json(const char *path, enum ckc_sfr_block_id *block_id, const char **title)
{
    char *data = NULL;
    size_t size = 0;
    int ret;

    ret = summary_read_file(path, &data, &size);
    if (ret) {
        return ret;
    }

    ret = summary_parse_subsystem(data, block_id);
    if (ret) {
        goto out_free;
    }

    ret = summary_apply_registers(data, *block_id);
    if (ret) {
        goto out_free;
    }

    ret = summary_apply_clocks(data, *block_id);
    if (!ret) {
        *title = ckc_app_sfr_block_title(*block_id);
    }

out_free:
    free(data);

    return ret;
}
