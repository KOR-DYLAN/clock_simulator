// SPDX-License-Identifier: BSD-3-Clause

#include <stdio.h>

#include "clkcfg.h"

#define CLKCFG_COL_IDX    4
#define CLKCFG_COL_BLOCK  12
#define CLKCFG_COL_HEX    10
#define CLKCFG_COL_CLOCK  28
#define CLKCFG_COL_REG    20
#define CLKCFG_COL_DETAIL 48

/* Left-aligned, cut or padded to exactly width columns. */
static void clkcfg_print_cell(const char *text, int width, const char *sep)
{
    printf("%-*.*s%s", width, width, text ? text : "-", sep);
}

static void clkcfg_print_rule(int width, const char *sep)
{
    int idx;

    for (idx = 0; idx < width; idx++) {
        putchar('-');
    }
    printf("%s", sep);
}

void clkcfg_print_writes(const char *title, const struct ckc_tool_reg_write *writes, uint32_t count)
{
    const char *block;
    char detail[CLKCFG_DETAIL_MAX];
    char idx[16];
    char phys[16];
    char value[16];
    uint32_t i;

    if (title) {
        printf("%s\r\n", title);
    }

    printf(" ");
    clkcfg_print_cell("idx", CLKCFG_COL_IDX, " | ");
    clkcfg_print_cell("block", CLKCFG_COL_BLOCK, " | ");
    clkcfg_print_cell("phys", CLKCFG_COL_HEX, " | ");
    clkcfg_print_cell("value", CLKCFG_COL_HEX, " | ");
    clkcfg_print_cell("clock", CLKCFG_COL_CLOCK, " | ");
    clkcfg_print_cell("reg", CLKCFG_COL_REG, " | ");
    clkcfg_print_cell("detail", CLKCFG_COL_DETAIL, "\r\n");

    printf("-");
    clkcfg_print_rule(CLKCFG_COL_IDX, "-+-");
    clkcfg_print_rule(CLKCFG_COL_BLOCK, "-+-");
    clkcfg_print_rule(CLKCFG_COL_HEX, "-+-");
    clkcfg_print_rule(CLKCFG_COL_HEX, "-+-");
    clkcfg_print_rule(CLKCFG_COL_CLOCK, "-+-");
    clkcfg_print_rule(CLKCFG_COL_REG, "-+-");
    clkcfg_print_rule(CLKCFG_COL_DETAIL, "\r\n");

    for (i = 0; i < count; i++) {
        if (ckc_format_reg_detail(&writes[i], detail, (uint32_t)sizeof(detail))) {
            detail[0] = '\0';
        }
        snprintf(idx, sizeof(idx), "[%2u]", (unsigned)i);
        snprintf(phys, sizeof(phys), "0x%08x", (unsigned)writes[i].phys_addr);
        snprintf(value, sizeof(value), "0x%08x", (unsigned)writes[i].value);
        block = ckc_app_sfr_block_reg_map_name(writes[i].block_id);

        printf(" ");
        clkcfg_print_cell(idx, CLKCFG_COL_IDX, " | ");
        clkcfg_print_cell(block ? block : "(unknown)", CLKCFG_COL_BLOCK, " | ");
        clkcfg_print_cell(phys, CLKCFG_COL_HEX, " | ");
        clkcfg_print_cell(value, CLKCFG_COL_HEX, " | ");
        clkcfg_print_cell(writes[i].clock_name, CLKCFG_COL_CLOCK, " | ");
        clkcfg_print_cell(writes[i].reg_name, CLKCFG_COL_REG, " | ");
        clkcfg_print_cell(detail, CLKCFG_COL_DETAIL, "\r\n");
    }
}
