// SPDX-License-Identifier: BSD-3-Clause
/* Read a JSON text from front to back. */

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ckc_app.h"
#include "summary_json.h"

#define SUMMARY_JSON_DEPTH_MAX 16U
#define SUMMARY_JSON_NUM_MAX   32U
#define SUMMARY_JSON_KEY_MAX   32U

static unsigned int summary_json_line(const struct summary_json *json)
{
    const char *at;
    unsigned int line = 1;

    for (at = json->text; at < json->cur; at++) {
        line += *at == '\n';
    }

    return line;
}

int summary_json_error(const struct summary_json *json, const char *text)
{
    printf("error: line %u: %s\r\n", summary_json_line(json), text);

    return -EINVAL;
}

static void summary_json_skip_space(struct summary_json *json)
{
    while (isspace((unsigned char)*json->cur)) {
        json->cur++;
    }
}

bool summary_json_is(struct summary_json *json, char first)
{
    summary_json_skip_space(json);

    return *json->cur == first;
}

static int summary_json_expect(struct summary_json *json, char want)
{
    char text[] = "'?' expected";

    if (!summary_json_is(json, want)) {
        text[1] = want;
        return summary_json_error(json, text);
    }
    json->cur++;

    return 0;
}

int summary_json_enter(struct summary_json *json, char open)
{
    json->first = true;

    return summary_json_expect(json, open);
}

int summary_json_next(struct summary_json *json, char close)
{
    bool first = json->first;
    int ret;

    json->first = false;
    if (summary_json_is(json, close)) {
        json->cur++;
        return 0;
    }

    ret = first ? 0 : summary_json_expect(json, ',');

    return ret ? ret : 1;
}

/* Text that does not fit is an error; without buf there is no limit. */
static int summary_json_scan_string(struct summary_json *json, char *buf, size_t size)
{
    static const char escapes[] = "\"\\/bfnrtu";
    size_t len = 0;
    int ret;

    ret = summary_json_expect(json, '"');
    if (ret) {
        return ret;
    }

    for (; *json->cur != '"'; json->cur++) {
        if ((unsigned char)*json->cur < 0x20) {
            return summary_json_error(json, "a string does not end");
        }
        if (*json->cur == '\\') {
            json->cur++;
            if (*json->cur == '\0' || !strchr(escapes, *json->cur)) {
                return summary_json_error(json, "unknown escape in a string");
            }
            /* no name or number has any of the others */
            if (buf && !strchr("\"\\/", *json->cur)) {
                return summary_json_error(json, "a plain string expected");
            }
        }
        if (buf && len + 1 >= size) {
            return summary_json_error(json, "a string is too long");
        }
        if (buf) {
            buf[len++] = *json->cur;
        }
    }
    json->cur++;
    if (buf) {
        buf[len] = '\0';
    }

    return 0;
}

int summary_json_read_string(struct summary_json *json, char *buf, size_t size)
{
    return summary_json_scan_string(json, buf, size);
}

int summary_json_read_key(struct summary_json *json, char *buf, size_t size)
{
    int ret;

    ret = summary_json_scan_string(json, buf, size);

    return ret ? ret : summary_json_expect(json, ':');
}

/* A number, true, false or null: everything up to the next comma, bracket or space */
static int summary_json_read_word(struct summary_json *json, char *buf, size_t size)
{
    size_t len;

    summary_json_skip_space(json);
    len = strcspn(json->cur, ",:[]{}\" \t\r\n");
    if (!len || len >= size) {
        return summary_json_error(json, "a value expected");
    }
    memcpy(buf, json->cur, len);
    buf[len] = '\0';
    json->cur += len;

    return 0;
}

int summary_json_read_bool(struct summary_json *json, bool *value)
{
    char word[SUMMARY_JSON_NUM_MAX];
    int ret;

    ret = summary_json_read_word(json, word, sizeof(word));
    if (ret) {
        return ret;
    }

    *value = !strcmp(word, "true");

    if (!*value && strcmp(word, "false")) {
        return summary_json_error(json, "true or false expected");
    }

    return 0;
}

int summary_json_read_number(struct summary_json *json, int64_t min, int64_t max, int64_t *value)
{
    char word[SUMMARY_JSON_NUM_MAX];
    long long num;
    char *end;
    int ret;

    ret = summary_json_is(json, '"') ? summary_json_scan_string(json, word, sizeof(word))
                                     : summary_json_read_word(json, word, sizeof(word));
    if (ret) {
        return ret;
    }

    errno = 0;
    num = strtoll(word, &end, 0);
    if (end == word || *end != '\0') {
        return summary_json_error(json, "a whole number expected");
    }
    if (errno || num < min || num > max) {
        summary_json_error(json, "a number is out of range");
        return -ERANGE;
    }
    *value = num;

    return 0;
}

/* true, false, null or a number; hexadecimal numbers are allowed as well. */
static int summary_json_skip_word(struct summary_json *json)
{
    char word[SUMMARY_JSON_NUM_MAX];
    char *end;
    int ret;

    ret = summary_json_read_word(json, word, sizeof(word));
    if (ret || !strcmp(word, "true") || !strcmp(word, "false") || !strcmp(word, "null")) {
        return ret;
    }
    strtod(word, &end);

    return *end == '\0' ? 0 : summary_json_error(json, "a value expected");
}

static int summary_json_skip_depth(struct summary_json *json, uint32_t depth)
{
    bool object = summary_json_is(json, '{');
    int ret;

    if (summary_json_is(json, '"')) {
        return summary_json_scan_string(json, NULL, 0);
    }
    if (!object && !summary_json_is(json, '[')) {
        return summary_json_skip_word(json);
    }
    if (depth == SUMMARY_JSON_DEPTH_MAX) {
        return summary_json_error(json, "too many levels");
    }

    ret = summary_json_enter(json, object ? '{' : '[');
    while (!ret) {
        ret = summary_json_next(json, object ? '}' : ']');
        if (ret <= 0) {
            return ret;
        }
        if (object) {
            ret = summary_json_scan_string(json, NULL, 0);
            ret = ret ? ret : summary_json_expect(json, ':');
            if (ret) {
                return ret;
            }
        }
        ret = summary_json_skip_depth(json, depth + 1);
    }

    return ret;
}

int summary_json_skip(struct summary_json *json)
{
    return summary_json_skip_depth(json, 0);
}

int summary_json_init(struct summary_json *json, const char *text)
{
    int ret;

    json->text = text;
    json->cur = text;
    json->first = false;

    if (!summary_json_is(json, '{')) {
        return summary_json_error(json, "'{' expected");
    }
    ret = summary_json_skip(json);
    if (!ret && !summary_json_is(json, '\0')) {
        ret = summary_json_error(json, "text behind the end");
    }

    return ret;
}

int summary_json_find(struct summary_json *json, const char *key)
{
    char name[SUMMARY_JSON_KEY_MAX];
    int ret;

    json->cur = json->text;
    ret = summary_json_enter(json, '{');
    if (ret) {
        return ret;
    }

    for (;;) {
        ret = summary_json_next(json, '}');
        if (ret <= 0) {
            return ret;
        }
        ret = summary_json_read_key(json, name, sizeof(name));
        if (ret) {
            return ret;
        }
        if (ckc_app_str_equal(name, key)) {
            return 1;
        }
        ret = summary_json_skip(json);
        if (ret) {
            return ret;
        }
    }
}
