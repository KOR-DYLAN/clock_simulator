/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Read a JSON text from front to back, without a copy of it.
 *
 * Every function that finds something it did not expect prints it with its line and returns a
 * negative error code.
 */

#ifndef SUMMARY_JSON_H
#define SUMMARY_JSON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct summary_json {
    const char *text;
    const char *cur;
    bool first; /* the next member or element is the first one */
};

/* Start with a text and check the syntax of all of it. */
int summary_json_init(struct summary_json *json, const char *text);

/* Go to the value of a key of the outermost object. 1 when it is there, 0 when not */
int summary_json_find(struct summary_json *json, const char *key);

/* Go into an object with '{' or into an array with '['. */
int summary_json_enter(struct summary_json *json, char open);

/* Go to the next member or element. 1 when there is one, 0 behind the closing bracket */
int summary_json_next(struct summary_json *json, char close);

/* Read the key of a member and go to its value. */
int summary_json_read_key(struct summary_json *json, char *buf, size_t size);

/* Is the value a string, an object and so on, by its first character? */
bool summary_json_is(struct summary_json *json, char first);

int summary_json_read_string(struct summary_json *json, char *buf, size_t size);
int summary_json_read_bool(struct summary_json *json, bool *value);

/* A whole number within the limits, or a string that holds one, such as "0x1d80" */
int summary_json_read_number(struct summary_json *json, int64_t min, int64_t max, int64_t *value);

/* Go behind a value of any type. */
int summary_json_skip(struct summary_json *json);

/* Print a text with the current line and return -EINVAL. */
int summary_json_error(const struct summary_json *json, const char *text);

#endif /* SUMMARY_JSON_H */
