// SPDX-License-Identifier: BSD-3-Clause
/* Print the clocks of one register block as a tree, with their rates and register fields. */

#include "ckc_host_mmio.h"
#include "ckc_target.h"
#include "ckc_tool_summary.h"

#define CKC_SUMMARY_DEPTH_MAX  20U
#define CKC_SUMMARY_NAME_WIDTH 63U
#define CKC_SUMMARY_RATE_WIDTH 16U
#define CKC_SUMMARY_RULE_WIDTH 159U

struct ckc_summary {
    enum ckc_sfr_block_id block_id;
    bool visited[NUM_CKC_NODE];
};

void ckc_summary_add_str(struct ckc_summary_line *line, const char *str)
{
    line->len = ckc_tool_append_str(line->text, sizeof(line->text), line->len, str);
}

void ckc_summary_add_dec(struct ckc_summary_line *line, const char *label, int64_t value,
                         uint32_t width)
{
    line->len = ckc_tool_append_dec(line->text, sizeof(line->text), line->len, label, value, width);
}

static void ckc_summary_add_hex(struct ckc_summary_line *line, uint32_t value, uint32_t digits)
{
    line->len = ckc_tool_append_hex(line->text, sizeof(line->text), line->len, value, digits);
}

void ckc_summary_add_offset(struct ckc_summary_line *line, uint16_t offset)
{
    ckc_summary_add_str(line, ", offset=");
    ckc_summary_add_hex(line, offset, 4);
}

void ckc_summary_add_status(struct ckc_summary_line *line, bool enable)
{
    ckc_summary_add_str(line, enable ? ", status  : enabled" : ", status  : disabled");
}

bool ckc_summary_is_in_block(const struct ckc_clock *clk, enum ckc_sfr_block_id block_id)
{
    return clk->type != CKC_CLK_TYPE_FIXED && clk->type != CKC_CLK_TYPE_EXTERNAL &&
           clk->block_id == block_id;
}

static void ckc_summary_print_rule(void)
{
    char rule[CKC_SUMMARY_RULE_WIDTH + 3];
    uint32_t idx;

    for (idx = 0; idx < CKC_SUMMARY_RULE_WIDTH; idx++) {
        rule[idx] = '=';
    }
    rule[idx++] = '\r';
    rule[idx++] = '\n';
    rule[idx] = '\0';

    ckc_log_puts(rule);
}

/* A root of another block prints its rate only, like a source. */
static void ckc_summary_print_node(const struct ckc_summary *summary, enum ckc_node_id node_id,
                                   uint32_t depth)
{
    const struct ckc_clock *clk = ckc_clock_get(node_id);
    struct ckc_summary_line line = { .len = 0 };
    char num[CKC_TOOL_NUM_SIZE];
    int64_t rate;

    if (!clk->name) {
        return;
    }

    while (depth-- > 0) {
        ckc_summary_add_str(&line, "    ");
    }
    ckc_summary_add_str(&line, clk->name);
    while (line.len < CKC_SUMMARY_NAME_WIDTH) {
        line.text[line.len++] = ' ';
    }
    line.len = CKC_SUMMARY_NAME_WIDTH;

    if (ckc_target_get_rate(node_id, &rate)) {
        rate = 0;
    }
    ckc_tool_format_number(num, rate, true);
    ckc_summary_add_str(&line, "rate: ");
    line.len =
        ckc_tool_append_field(line.text, sizeof(line.text), line.len, num, CKC_SUMMARY_RATE_WIDTH);
    ckc_summary_add_str(&line, " [Hz]");
    if (ckc_summary_is_in_block(clk, summary->block_id)) {
        ckc_target_summary_add_node(&line, node_id, clk);
    }
    ckc_summary_add_str(&line, "\r\n");

    ckc_log_puts(line.text);
}

/*
 * The block is compared before any register access: reading a mux of another block touches a CMU
 * whose power or clock domain may be down, which hangs the bus on silicon.
 */
static enum ckc_node_id ckc_summary_next_child(const struct ckc_summary *summary,
                                               enum ckc_node_id parent_id)
{
    uint32_t id;

    for (id = 0; id < NUM_CKC_NODE; id++) {
        if (!summary->visited[id] &&
            ckc_summary_is_in_block(&ckc_clock_table[id], summary->block_id) &&
            ckc_host_get_parent((enum ckc_node_id)id) == parent_id) {
            return (enum ckc_node_id)id;
        }
    }

    return CKC_INVALID_NODE_ID;
}

static void ckc_summary_print_tree(struct ckc_summary *summary, enum ckc_node_id node_id,
                                   uint32_t depth)
{
    enum ckc_node_id child_id;

    if (depth == CKC_SUMMARY_DEPTH_MAX) {
        return;
    }

    ckc_summary_print_node(summary, node_id, depth);

    child_id = ckc_summary_next_child(summary, node_id);
    while (child_id != CKC_INVALID_NODE_ID) {
        summary->visited[child_id] = true;
        ckc_summary_print_tree(summary, child_id, depth + 1);
        child_id = ckc_summary_next_child(summary, node_id);
    }
}

/**
 * ckc_target_show_clock_summary() - Print the clock tree of one register block
 * @name: Title printed in the header or NULL for "-"
 * @block_id: Register block whose clocks are printed
 *
 * A tree starts at each root that feeds at least one clock of the block. A node is listed under the
 * source the hardware currently selects and is printed only once.
 *
 * Return: 0 or a negative error code.
 */
int ckc_target_show_clock_summary(const char *name, enum ckc_sfr_block_id block_id)
{
    struct ckc_summary summary = { .block_id = block_id };
    struct ckc_summary_line line = { .len = 0 };
    uint32_t id;

    ckc_summary_add_str(&line, "CKC Clock Summary: ");
    ckc_summary_add_str(&line, name ? name : "-");
    ckc_summary_add_str(&line, ", base=0x");
    ckc_summary_add_hex(&line, (uint32_t)ckc_mmio_get_phys(block_id, CKC_DEFAULT_MMIO_PATH), 8);
    ckc_summary_add_str(&line, "\r\n");

    ckc_summary_print_rule();
    ckc_log_puts(line.text);
    ckc_summary_print_rule();

    for (id = 0; id < NUM_CKC_NODE; id++) {
        if (ckc_target_summary_is_root(&ckc_clock_table[id], block_id) &&
            ckc_summary_next_child(&summary, (enum ckc_node_id)id) != CKC_INVALID_NODE_ID) {
            ckc_summary_print_tree(&summary, (enum ckc_node_id)id, 0);
        }
    }

    return 0;
}
