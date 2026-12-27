// SPDX-License-Identifier: BSD-3-Clause
/* Load a binary register dump or a JSON clock configuration into the simulated MMIO. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "summary.h"
#include "summary_json.h"

#define SUMMARY_FILE_MAX (1024U * 1024U)
#define SUMMARY_STR_MAX  4096U

#define SUMMARY_KEY_MAX        24U
#define SUMMARY_PLL_FIELDS_MAX 16U

/* A key of "pll" that names a field of the PLL configuration */
struct summary_pll_field {
    char name[SUMMARY_KEY_MAX];
    int64_t value;
};

/* One object of "clocks" */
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

/* Hz, or a string with a unit such as "24MHz" */
static int summary_read_rate(struct summary_json *json, int64_t *rate)
{
    char buf[96];
    int ret;

    if (!summary_json_is(json, '"')) {
        return summary_json_read_number(json, 0, INT64_MAX, rate);
    }

    ret = summary_json_read_string(json, buf, sizeof(buf));
    if (!ret && ckc_app_parse_rate(buf, rate)) {
        printf("error: invalid rate '%s'\r\n", buf);
        ret = -EINVAL;
    }

    return ret;
}

static int summary_read_node(struct summary_json *json, const char *what,
                             enum ckc_node_id *node_id)
{
    char buf[96];
    int ret;

    ret = summary_json_read_string(json, buf, sizeof(buf));
    if (!ret && ckc_app_lookup_node(buf, node_id)) {
        printf("error: unknown %s '%s'\r\n", what, buf);
        ret = -ENOENT;
    }

    return ret;
}

static int summary_read_u32(struct summary_json *json, uint32_t *value)
{
    int64_t num = 0;
    int ret;

    ret = summary_json_read_number(json, 0, UINT32_MAX, &num);
    *value = (uint32_t)num;

    return ret;
}

/* Keys that no one asks for, such as a note, do no harm, but a misspelled one should be seen. */
static int summary_skip_unknown(struct summary_json *json, const char *key)
{
    printf("warning: key '%s' is not known and has no effect\r\n", key);

    return summary_json_skip(json);
}

/* A field of the PLL configuration: a number, or true or false */
static int summary_read_pll_field(struct summary_json *json, const char *name,
                                  struct summary_clock_entry *entry)
{
    struct summary_pll_field *field;
    bool flag;
    int ret;

    if (entry->num_pll_fields == SUMMARY_PLL_FIELDS_MAX) {
        return summary_json_error(json, "too many pll fields");
    }
    field = &entry->pll_fields[entry->num_pll_fields++];
    snprintf(field->name, sizeof(field->name), "%s", name);

    if (summary_json_is(json, 't') || summary_json_is(json, 'f')) {
        ret = summary_json_read_bool(json, &flag);
        field->value = !ret && flag;
        return ret;
    }

    return summary_json_read_number(json, INT64_MIN, INT64_MAX, &field->value);
}

static int summary_read_pll(struct summary_json *json, struct summary_clock_entry *entry)
{
    char key[SUMMARY_KEY_MAX];
    int ret;

    entry->has_pll = true;

    for (ret = summary_json_enter(json, '{'); !ret;) {
        ret = summary_json_next(json, '}');
        if (ret <= 0) {
            break;
        }
        ret = summary_json_read_key(json, key, sizeof(key));
        if (ret) {
            break;
        }

        if (ckc_app_str_equal(key, "enable")) {
            entry->has_enable = true;
            ret = summary_json_read_bool(json, &entry->enable);
        } else if (ckc_app_str_equal(key, "rate")) {
            entry->pll_has_rate = true;
            ret = summary_read_rate(json, &entry->pll_rate);
        } else {
            ret = summary_read_pll_field(json, key, entry);
        }
    }

    return ret;
}

static int summary_read_clock_value(struct summary_json *json, const char *key,
                                    struct summary_clock_entry *entry)
{
    if (ckc_app_str_equal(key, "node")) {
        entry->has_node = true;
        return summary_read_node(json, "clock", &entry->id);
    }
    if (ckc_app_str_equal(key, "parent")) {
        entry->has_parent = true;
        return summary_read_node(json, "parent", &entry->parent_id);
    }
    if (ckc_app_str_equal(key, "rate")) {
        entry->has_rate = true;
        return summary_read_rate(json, &entry->rate);
    }
    if (ckc_app_str_equal(key, "mux")) {
        entry->has_mux = true;
        return summary_read_u32(json, &entry->mux);
    }
    if (ckc_app_str_equal(key, "div")) {
        entry->has_div = true;
        return summary_read_u32(json, &entry->div);
    }
    if (ckc_app_str_equal(key, "enable")) {
        entry->has_enable = true;
        return summary_json_read_bool(json, &entry->enable);
    }
    if (ckc_app_str_equal(key, "pll")) {
        return summary_read_pll(json, entry);
    }

    return summary_skip_unknown(json, key);
}

/* { "node": ..., ... }, applied when all of it is read */
static int summary_load_clock(struct summary_json *json, enum ckc_sfr_block_id block_id)
{
    struct summary_clock_entry entry = { 0 };
    char key[SUMMARY_KEY_MAX];
    int ret;

    for (ret = summary_json_enter(json, '{'); !ret;) {
        ret = summary_json_next(json, '}');
        if (ret <= 0) {
            break;
        }
        ret = summary_json_read_key(json, key, sizeof(key));
        ret = ret ? ret : summary_read_clock_value(json, key, &entry);
    }
    if (ret) {
        return ret;
    }

    if (!entry.has_node) {
        return summary_json_error(json, "clock entry missing node");
    }
    if (!summary_clock_in_subsystem(entry.id, block_id)) {
        printf("error: node '%s' is not in target subsystem\r\n", summary_name(entry.id));
        return -ENOENT;
    }

    return summary_apply_clock_entry(&entry);
}

/* { "offset": ..., "value": ... } */
static int summary_load_register(struct summary_json *json, enum ckc_sfr_block_id block_id)
{
    char key[SUMMARY_KEY_MAX];
    bool has_offset = false;
    bool has_value = false;
    uint32_t offset = 0;
    uint32_t value = 0;
    int ret;

    for (ret = summary_json_enter(json, '{'); !ret;) {
        ret = summary_json_next(json, '}');
        if (ret <= 0) {
            break;
        }
        ret = summary_json_read_key(json, key, sizeof(key));
        if (ret) {
            break;
        }

        if (ckc_app_str_equal(key, "offset")) {
            has_offset = true;
            ret = summary_read_u32(json, &offset);
        } else if (ckc_app_str_equal(key, "value")) {
            has_value = true;
            ret = summary_read_u32(json, &value);
        } else {
            ret = summary_skip_unknown(json, key);
        }
    }
    if (ret) {
        return ret;
    }
    if (!has_offset || !has_value) {
        return summary_json_error(json, "register entry missing offset/value");
    }

    ret = ckc_write_sfr(block_id, offset, value);
    if (ret) {
        printf("error: cannot write register offset 0x%x (%d)\r\n", (unsigned)offset, ret);
    }

    return ret;
}

/* Call load for each element of an array of the outermost object; the array may be missing. */
static int summary_load_list(struct summary_json *json, const char *key,
                             enum ckc_sfr_block_id block_id,
                             int (*load)(struct summary_json *json, enum ckc_sfr_block_id block_id))
{
    int ret;

    ret = summary_json_find(json, key);
    if (ret <= 0) {
        return ret;
    }

    for (ret = summary_json_enter(json, '['); !ret;) {
        ret = summary_json_next(json, ']');
        if (ret <= 0) {
            break;
        }
        ret = load(json, block_id);
    }

    return ret;
}

static int summary_load_subsystem(struct summary_json *json, enum ckc_sfr_block_id *block_id)
{
    char name[32];
    int ret;

    ret = summary_json_find(json, "subsystem");
    if (!ret) {
        printf("error: json missing required subsystem field\r\n");
        return -EINVAL;
    }

    ret = ret < 0 ? ret : summary_json_read_string(json, name, sizeof(name));
    if (!ret && ckc_app_lookup_sfr_block(name, block_id)) {
        printf("error: json subsystem '%s' is unknown\r\n", name);
        ret = -EINVAL;
    }

    return ret;
}

int summary_load_json(const char *path, enum ckc_sfr_block_id *block_id, const char **title)
{
    struct summary_json json;
    char *data = NULL;
    size_t size = 0;
    int ret;

    ret = summary_read_file(path, &data, &size);
    if (ret) {
        return ret;
    }

    ret = summary_json_init(&json, data);
    ret = ret ? ret : summary_load_subsystem(&json, block_id);
    ret = ret ? ret : summary_load_list(&json, "registers", *block_id, summary_load_register);
    ret = ret ? ret : summary_load_list(&json, "clocks", *block_id, summary_load_clock);
    if (!ret) {
        *title = ckc_app_sfr_block_title(*block_id);
    }
    free(data);

    return ret;
}
