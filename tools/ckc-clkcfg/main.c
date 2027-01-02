// SPDX-License-Identifier: BSD-3-Clause
/*
 * ckc-clkcfg: configure a clock through the driver API, then print the register
 * writes that reproduce it.
 */

#include <stdio.h>
#include <string.h>

#include "clkcfg.h"

#define CLKCFG_WRITE_CAP 64U
#define CLKCFG_NAME_MAX  96U
#define CLKCFG_TITLE_MAX 224U

struct clkcfg_cli {
    uint32_t path;
    const char *node_spec;
    const char *pll_spec;
    int trace;
};

static uint32_t clkcfg_mmio_path = CKC_DEFAULT_MMIO_PATH;

static const char *clkcfg_kind_name(int info_result, const struct ckc_tool_node_info *info)
{
    static const char *const names[] = { "fixed", "external", "pll", "mux", "div", "gate" };

    if (info_result != 0) {
        return "null";
    }

    if ((uint32_t)info->kind >= (uint32_t)(sizeof(names) / sizeof(names[0]))) {
        return "unknown";
    }

    return names[(uint32_t)info->kind];
}

static void clkcfg_usage(const char *argv0)
{
    printf("Usage:\r\n");
    printf("  %s --path <path> --node <name|id>,<freq> [--pll <name|id>,<freq>] [--trace]\r\n",
           argv0);
    printf("\r\n");
    printf("Options:\r\n");
    printf("  --path <path>       Physical address view for clkcfg output\r\n");
    printf("                      (default: build DEFAULT_CKC_MMIO_PATH)\r\n");
    printf("  --node <name|id>,<freq>   Target mux/div/gate/PLL node and rate\r\n");
    printf("  --pll <name|id>,<freq>    PLL source and rate (optional)\r\n");
    printf("  --trace             Show each register access of the driver, at the addresses\r\n");
    printf("                      of the default path\r\n");
    printf("\r\n");
    printf("freq accepts Hz, kHz, MHz, GHz (e.g. 48000000Hz, 48MHz, 48M)\r\n");
    printf("\r\n");
    printf("Examples:\r\n");
    printf("  %s --node uart0_div,48MHz\r\n", argv0);
    printf("  %s --path system --pll pll0,2GHz --node timer_gate,125MHz\r\n", argv0);
    printf("\r\n");
    ckc_app_print_clock_list();
}

#ifdef CONFIG_TRACE
static void clkcfg_print_trace(const char *text)
{
    for (; *text; text++) {
        if (*text == '\n') {
            putchar('\r');
        }
        putchar(*text);
    }
}
#endif

static int clkcfg_start_trace(void)
{
#ifdef CONFIG_TRACE
    ckc_set_trace_hook(clkcfg_print_trace, CKC_TRACE_F_READBACK);

    return 1;
#else
    printf("error: --trace needs a build with CLOCK_TRACE=ON\r\n");

    return 0;
#endif
}

static int clkcfg_parse_path(const char *arg, uint32_t *path)
{
    if (ckc_app_lookup_mmio_path(arg, path)) {
        printf("error: unknown --path\r\n");
        return 0;
    }

    return 1;
}

/* "<name|id>,<freq>" -> name (copied into name_buf) and rate_text. */
static int clkcfg_split_spec(const char *spec, char *name_buf, size_t name_size,
                             const char **rate_text)
{
    const char *comma = strchr(spec, ',');
    size_t len;

    if (!comma || comma == spec) {
        return 0;
    }

    len = (size_t)(comma - spec);
    if (len >= name_size) {
        return 0;
    }

    memcpy(name_buf, spec, len);
    name_buf[len] = '\0';
    *rate_text = comma + 1;

    return 1;
}

static int clkcfg_report(enum ckc_node_id node_id, const char *summary)
{
    struct ckc_tool_reg_write writes[CLKCFG_WRITE_CAP];
    char title[CLKCFG_TITLE_MAX];
    uint32_t count = 0;
    int ret;

    ret = ckc_dump_node_regs(node_id, clkcfg_mmio_path, writes, CLKCFG_WRITE_CAP, &count);
    if (ret && ret != -ERANGE) {
        printf("error: ckc_clkcfg_dump_node failed (%d)\r\n", ret);
        return 1;
    }

    snprintf(title, sizeof(title), "%s writes=%u", summary, (unsigned)count);
    if (ret == -ERANGE) {
        printf("warning: write buffer truncated (need %u)\r\n", (unsigned)count);
        count = CLKCFG_WRITE_CAP;
    }
    clkcfg_print_writes(title, writes, count);

    return 0;
}

static int clkcfg_run_single(const char *node_spec)
{
    char name_buf[CLKCFG_NAME_MAX];
    char title[CLKCFG_TITLE_MAX];
    const char *rate_text = NULL;
    const char *name;
    enum ckc_node_id id = CKC_INVALID_NODE_ID;
    enum ckc_node_id pll_id = CKC_INVALID_NODE_ID;
    int ret;
    int64_t rate = 0;
    int64_t actual = 0;
    size_t len;

    if (!clkcfg_split_spec(node_spec, name_buf, sizeof(name_buf), &rate_text)) {
        printf("error: invalid --node format (use <name|id>,<freq>)\r\n");
        return 1;
    }
    if (ckc_app_lookup_node(name_buf, &id)) {
        printf("error: unknown clock '%s'\r\n", name_buf);
        return 1;
    }
    if (ckc_app_parse_rate(rate_text, &rate)) {
        printf("error: invalid node rate '%s'\r\n", rate_text);
        return 1;
    }

    ret = ckc_setup_clock(id, rate, &pll_id);
    if (ret) {
        printf("error: clock setup failed (%d)\r\n", ret);
        return 1;
    }

    name = ckc_get_name(id);
    snprintf(title, sizeof(title), "clkcfg clock=%s id=%d rate=%lldHz path=%s",
             name ? name : "(unknown)", (int)id, (long long)rate,
             ckc_app_mmio_path_name(clkcfg_mmio_path));

    len = strlen(title);
    if (pll_id != CKC_INVALID_NODE_ID && pll_id != id && !ckc_get_rate(pll_id, &actual)) {
        name = ckc_get_name(pll_id);
        snprintf(&title[len], sizeof(title) - len, " src=%s@%lldHz", name ? name : "(unknown)",
                 (long long)actual);
        len = strlen(title);
    }
    if (!ckc_get_rate(id, &actual) && actual != rate) {
        snprintf(&title[len], sizeof(title) - len, " actual=%lldHz", (long long)actual);
    }

    return clkcfg_report(id, title);
}

static int clkcfg_run_pll_then_leaf(const char *pll_spec, const char *node_spec)
{
    char pll_name[CLKCFG_NAME_MAX];
    char leaf_name[CLKCFG_NAME_MAX];
    char title[CLKCFG_TITLE_MAX];
    const char *pll_rate_text = NULL;
    const char *leaf_rate_text = NULL;
    struct ckc_tool_node_info pll_info;
    struct ckc_tool_node_info leaf_info;
    enum ckc_node_id pll_id = CKC_INVALID_NODE_ID;
    enum ckc_node_id leaf_id = CKC_INVALID_NODE_ID;
    int ret;
    int64_t pll_rate = 0;
    int64_t leaf_rate = 0;

    if (!clkcfg_split_spec(pll_spec, pll_name, sizeof(pll_name), &pll_rate_text)) {
        printf("error: invalid --pll format (use <name|id>,<freq>)\r\n");
        return 1;
    }
    if (!clkcfg_split_spec(node_spec, leaf_name, sizeof(leaf_name), &leaf_rate_text)) {
        printf("error: invalid --node format (use <name|id>,<freq>)\r\n");
        return 1;
    }
    if (ckc_app_lookup_node(pll_name, &pll_id)) {
        printf("error: unknown pll '%s'\r\n", pll_name);
        return 1;
    }
    if (ckc_app_parse_rate(pll_rate_text, &pll_rate)) {
        printf("error: invalid pll rate '%s'\r\n", pll_rate_text);
        return 1;
    }
    if (ckc_app_lookup_node(leaf_name, &leaf_id)) {
        printf("error: unknown node '%s'\r\n", leaf_name);
        return 1;
    }
    if (ckc_app_parse_rate(leaf_rate_text, &leaf_rate)) {
        printf("error: invalid node rate '%s'\r\n", leaf_rate_text);
        return 1;
    }

    ret = ckc_get_node_info(pll_id, &pll_info);
    if (ret || pll_info.kind != CKC_TOOL_KIND_PLL) {
        printf("error: '%s' is not a pll (type=%s)\r\n", pll_name,
               clkcfg_kind_name(ret, &pll_info));
        return 1;
    }

    ret = ckc_get_node_info(leaf_id, &leaf_info);
    if (ret || (leaf_info.kind != CKC_TOOL_KIND_MUX && leaf_info.kind != CKC_TOOL_KIND_DIV &&
                leaf_info.kind != CKC_TOOL_KIND_GATE)) {
        printf("error: '%s' is not a mux/div/gate (type=%s)\r\n", leaf_name,
               clkcfg_kind_name(ret, &leaf_info));
        return 1;
    }

    ret = ckc_setup_pll_then_leaf(pll_id, pll_rate, leaf_id, leaf_rate);
    if (ret == -ENODEV) {
        printf("fail: pll '%s' cannot be used as a parent of '%s'\r\n", pll_name, leaf_name);
        return 1;
    }
    if (ret) {
        printf("error: clock setup failed (%d)\r\n", ret);
        return 1;
    }

    snprintf(title, sizeof(title), "clkcfg pll=%s(%d)@%lldHz -> node=%s(%d)@%lldHz path=%s",
             pll_info.name, (int)pll_id, (long long)pll_rate, leaf_info.name, (int)leaf_id,
             (long long)leaf_rate, ckc_app_mmio_path_name(clkcfg_mmio_path));

    return clkcfg_report(leaf_id, title);
}

static int clkcfg_parse_args(int argc, char **argv, struct clkcfg_cli *cli)
{
    const char *arg;
    int argi = 1;
    int ok = 1;

    cli->path = CKC_DEFAULT_MMIO_PATH;
    cli->node_spec = NULL;
    cli->pll_spec = NULL;
    cli->trace = 0;

    while (argi < argc && ok) {
        arg = argv[argi];

        if ((argi + 1) < argc && !strcmp(arg, "--path")) {
            ok = clkcfg_parse_path(argv[argi + 1], &cli->path);
            argi += 2;
        } else if (!strncmp(arg, "--path=", 7)) {
            ok = clkcfg_parse_path(&arg[7], &cli->path);
            argi += 1;
        } else if ((argi + 1) < argc && !strcmp(arg, "--node")) {
            cli->node_spec = argv[argi + 1];
            argi += 2;
        } else if (!strncmp(arg, "--node=", 7)) {
            cli->node_spec = &arg[7];
            argi += 1;
        } else if ((argi + 1) < argc && !strcmp(arg, "--pll")) {
            cli->pll_spec = argv[argi + 1];
            argi += 2;
        } else if (!strncmp(arg, "--pll=", 6)) {
            cli->pll_spec = &arg[6];
            argi += 1;
        } else if (!strcmp(arg, "--trace")) {
            cli->trace = 1;
            argi += 1;
        } else {
            printf("error: unknown option '%s'\r\n", arg);
            ok = 0;
        }
    }

    if (ok && !cli->node_spec) {
        printf("error: --node is required\r\n");
        ok = 0;
    }

    return ok;
}

int main(int argc, char **argv)
{
    struct clkcfg_cli cli;
    int ret;
    uint32_t num_nodes = 0;

    ckc_app_init();

    ckc_init();

    if (argc == 2 &&
        (!strcmp(argv[1], "-h") || !strcmp(argv[1], "--help") || !strcmp(argv[1], "help"))) {
        clkcfg_usage(argv[0]);
        return 0;
    }

    ret = ckc_get_num_nodes(&num_nodes);
    if (ret) {
        printf("error: ckc host tool support not available (%d)\r\n", ret);
        return 1;
    }

    if (!clkcfg_parse_args(argc, argv, &cli)) {
        clkcfg_usage(argv[0]);
        return 1;
    }

    clkcfg_mmio_path = cli.path;
    if (cli.trace && !clkcfg_start_trace()) {
        return 1;
    }

    return cli.pll_spec ? clkcfg_run_pll_then_leaf(cli.pll_spec, cli.node_spec)
                        : clkcfg_run_single(cli.node_spec);
}
