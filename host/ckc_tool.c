// SPDX-License-Identifier: BSD-3-Clause
/*
 * Clock tool API.
 *
 * Parameter checks and target dispatch for ckc_tool.h, the text output hook and the text formatting
 * helpers shared by the target tool sources.
 */

#include <string.h>

#include "ckc_tool.h"
#include "ckc_tool_internal.h"

static ckc_log_hook_t ckc_log_hook = NULL;

/**
 * ckc_get_num_nodes() - Get the number of clock nodes
 * @num_nodes: Number of clock nodes; valid node IDs are 0 to @num_nodes - 1
 *
 * Return: 0 or a negative error code.
 */
int ckc_get_num_nodes(uint32_t *num_nodes)
{
    if (!num_nodes) {
        return -EINVAL;
    }

    return ckc_target_get_num_nodes(num_nodes);
}

/**
 * ckc_get_node_info() - Get the name, kind, register block and parent count of a clock node
 * @node_id: Clock node identifier
 * @info: Node information
 *
 * Return: 0 or a negative error code.
 */
int ckc_get_node_info(enum ckc_node_id node_id, struct ckc_tool_node_info *info)
{
    if (!info) {
        return -EINVAL;
    }

    return ckc_target_get_node_info(node_id, info);
}

/**
 * ckc_tool_pll_load_field() - Read a field of a PLL configuration by its description
 * @config: PLL configuration
 * @field: Field, from the PLL format of the node
 *
 * Return: Value of the field.
 */
int64_t ckc_tool_pll_load_field(const union ckc_pll_config *config,
                                const struct ckc_tool_pll_field *field)
{
    const uint8_t *at = (const uint8_t *)config + field->offset;
    uint16_t half;
    int64_t wide;

    if (field->size == sizeof(uint8_t)) {
        return *at;
    }
    if (field->size == sizeof(half)) {
        memcpy(&half, at, sizeof(half));
        return half;
    }
    memcpy(&wide, at, sizeof(wide));

    return wide;
}

/**
 * ckc_tool_pll_store_field() - Write a field of a PLL configuration by its description
 * @config: PLL configuration
 * @field: Field, from the PLL format of the node
 * @value: Value within the limits of the field
 */
void ckc_tool_pll_store_field(union ckc_pll_config *config, const struct ckc_tool_pll_field *field,
                              int64_t value)
{
    uint8_t *at = (uint8_t *)config + field->offset;
    uint16_t half = (uint16_t)value;

    if (field->size == sizeof(uint8_t)) {
        *at = (uint8_t)value;
    } else if (field->size == sizeof(half)) {
        memcpy(at, &half, sizeof(half));
    } else {
        memcpy(at, &value, sizeof(value));
    }
}

/**
 * ckc_get_sfr_block_info() - Get the names of a register block
 * @block_id: Register block identifier
 * @info: Block names
 *
 * Return: 0 or a negative error code.
 */
int ckc_get_sfr_block_info(enum ckc_sfr_block_id block_id, struct ckc_tool_sfr_block_info *info)
{
    if (!info) {
        return -EINVAL;
    }

    return ckc_target_get_sfr_block_info(block_id, info);
}

/**
 * ckc_get_mmio_path_info() - Get the names of an MMIO path
 * @path: MMIO path, the bus view used for physical addresses
 * @info: Path names
 *
 * Return: 0 or a negative error code.
 */
int ckc_get_mmio_path_info(enum ckc_mmio_path path, struct ckc_tool_mmio_path_info *info)
{
    if (!info) {
        return -EINVAL;
    }

    return ckc_target_get_mmio_path_info(path, info);
}

/**
 * ckc_get_sfr_size() - Get the size of the register region of a register block
 * @block_id: Register block identifier
 * @size: Region size in bytes
 *
 * Return: 0, -ENXIO if the block has no register region, or another error.
 */
int ckc_get_sfr_size(enum ckc_sfr_block_id block_id, uint32_t *size)
{
    if (!size) {
        return -EINVAL;
    }

    return ckc_target_get_sfr_size(block_id, size);
}

/**
 * ckc_load_sfr_image() - Replace the register region of a register block with an image
 * @block_id: Register block identifier
 * @data: Register image
 * @size: Image size in bytes (at most the region size)
 *
 * The region is cleared, then @data is copied to its start.
 *
 * Return: 0, -EOPNOTSUPP if one image cannot hold the state of the block, or another error.
 */
int ckc_load_sfr_image(enum ckc_sfr_block_id block_id, const uint8_t *data, uint32_t size)
{
    if (!data && size) {
        return -EINVAL;
    }

    return ckc_target_load_sfr_image(block_id, data, size);
}

/**
 * ckc_write_sfr() - Write one 32-bit register of a register block
 * @block_id: Register block identifier
 * @offset: Register offset in the block
 * @value: Register value
 *
 * Return: 0 or a negative error code.
 */
int ckc_write_sfr(enum ckc_sfr_block_id block_id, uint32_t offset, uint32_t value)
{
    return ckc_target_write_sfr(block_id, offset, value);
}

/**
 * ckc_setup_clock() - Configure a node to a rate, choosing its parent and PLL
 * @node_id: Clock node identifier
 * @rate: Requested rate in Hz
 * @pll_id: PLL that sources the node, CKC_INVALID_NODE_ID if none
 *
 * A parent that already produces the rate is preferred; otherwise an upstream PLL is
 * programmed to a rate the node divides down from exactly.
 *
 * Return: 0 or a negative error code.
 */
int ckc_setup_clock(enum ckc_node_id node_id, int64_t rate, enum ckc_node_id *pll_id)
{
    if (!pll_id) {
        return -EINVAL;
    }

    return ckc_target_setup_clock(node_id, rate, pll_id);
}

/**
 * ckc_setup_pll_then_leaf() - Program a PLL, then route a node to it and set the node rate
 * @pll_id: PLL node identifier
 * @pll_rate: PLL rate in Hz
 * @leaf_id: MUX, DIV or GATE node identifier
 * @leaf_rate: Node rate in Hz
 *
 * Return: 0, -ENODEV if the node cannot be sourced from the PLL, or another
 * error.
 */
int ckc_setup_pll_then_leaf(enum ckc_node_id pll_id, int64_t pll_rate, enum ckc_node_id leaf_id,
                            int64_t leaf_rate)
{
    return ckc_target_setup_pll_then_leaf(pll_id, pll_rate, leaf_id, leaf_rate);
}

/**
 * ckc_dump_node_regs() - List the register writes that reproduce the state of a node
 * @node_id: Clock node identifier
 * @path: MMIO path used for the physical addresses
 * @writes: Register writes
 * @capacity: Number of entries in @writes
 * @count: Number of writes
 *
 * The writes cover the node and its sources, ordered from the PLL or source down to the node.
 * @count is set to the full number of writes even if @capacity is too small.
 *
 * Return: 0, -ERANGE if @capacity is too small, or another error.
 */
int ckc_dump_node_regs(enum ckc_node_id node_id, enum ckc_mmio_path path,
                       struct ckc_tool_reg_write *writes, uint32_t capacity, uint32_t *count)
{
    if (!writes || !count) {
        return -EINVAL;
    }

    return ckc_target_dump_node_regs(node_id, path, writes, capacity, count);
}

/**
 * ckc_format_reg_detail() - Decode the fields of a register write as text
 * @write: Register write from ckc_dump_node_regs()
 * @buf: NUL-terminated text, cut to @buf_size
 * @buf_size: Size of @buf in bytes
 *
 * The text lists the fields as name=value, e.g. "divratio=15 divisor=16".
 *
 * Return: 0 or a negative error code.
 */
int ckc_format_reg_detail(const struct ckc_tool_reg_write *write, char *buf, uint32_t buf_size)
{
    if (!write || !buf || !buf_size) {
        return -EINVAL;
    }

    buf[0] = '\0';

    return ckc_target_format_reg_detail(write, buf, buf_size);
}

/**
 * ckc_set_log_hook() - Register the text output callback of ckc_show_clock_summary()
 * @hook: Output callback or NULL to clear it
 */
void ckc_set_log_hook(ckc_log_hook_t hook)
{
    ckc_log_hook = hook;
}

/**
 * ckc_show_clock_summary() - Print the clock tree of one register block through the output hook
 * @name: Title printed in the header or NULL for "-"
 * @block_id: Register block whose clocks are printed
 *
 * Return: 0 or a negative error code.
 */
int ckc_show_clock_summary(const char *name, enum ckc_sfr_block_id block_id)
{
    return ckc_target_show_clock_summary(name, block_id);
}

/**
 * ckc_log_puts() - Write a text string through the registered output hook
 * @str: NUL-terminated text
 *
 * Drops the text when no hook is registered.
 */
void ckc_log_puts(const char *str)
{
    if (ckc_log_hook && str) {
        ckc_log_hook(str);
    }
}

uint32_t ckc_tool_append_str(char *buf, uint32_t buf_size, uint32_t pos, const char *str)
{
    if (pos >= buf_size) {
        return pos;
    }

    while (*str != '\0' && pos + 1 < buf_size) {
        buf[pos++] = *str++;
    }
    buf[pos] = '\0';

    return pos;
}

/* Right-aligned within width columns. */
uint32_t ckc_tool_append_field(char *buf, uint32_t buf_size, uint32_t pos, const char *str,
                               uint32_t width)
{
    uint32_t len = 0;

    while (str[len] != '\0') {
        len++;
    }

    while (len < width && (pos + 1) < buf_size) {
        buf[pos] = ' ';
        pos++;
        len++;
    }

    return ckc_tool_append_str(buf, buf_size, pos, str);
}

/* label, then value in decimal right-aligned within width columns. */
uint32_t ckc_tool_append_dec(char *buf, uint32_t buf_size, uint32_t pos, const char *label,
                             int64_t value, uint32_t width)
{
    char num[CKC_TOOL_NUM_SIZE];

    ckc_tool_format_number(num, value, false);

    return ckc_tool_append_field(buf, buf_size, ckc_tool_append_str(buf, buf_size, pos, label), num,
                                 width);
}

/* Lower-case hexadecimal with exactly the given number of digits (at most 8). */
uint32_t ckc_tool_append_hex(char *buf, uint32_t buf_size, uint32_t pos, uint32_t value,
                             uint32_t digits)
{
    char hex[9];
    uint32_t idx;

    if (digits > 8) {
        digits = 8;
    }

    for (idx = digits; idx > 0; idx--) {
        hex[idx - 1] = "0123456789abcdef"[value & 0xF];
        value >>= 4;
    }
    hex[digits] = '\0';

    return ckc_tool_append_str(buf, buf_size, pos, hex);
}

/* Decimal text of value; with commas set, digits are grouped by three. */
void ckc_tool_format_number(char *buf, int64_t value, bool commas)
{
    char rev[CKC_TOOL_NUM_SIZE];
    uint64_t mag = value < 0 ? ((uint64_t)0 - (uint64_t)value) : (uint64_t)value;
    uint32_t len = 0;
    uint32_t digits = 0;
    uint32_t idx;

    do {
        if (commas && digits != 0 && (digits % 3) == 0) {
            rev[len] = ',';
            len++;
        }
        rev[len] = (char)((uint32_t)'0' + (uint32_t)(mag % 10));
        len++;
        digits++;
        mag /= 10;
    } while (mag != 0);

    if (value < 0) {
        rev[len] = '-';
        len++;
    }

    for (idx = 0; idx < len; idx++) {
        buf[idx] = rev[len - 1 - idx];
    }
    buf[len] = '\0';
}
