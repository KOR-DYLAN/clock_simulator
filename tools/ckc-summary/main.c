// SPDX-License-Identifier: BSD-3-Clause
/*
 * ckc-summary: load subsystem clock state from a binary register dump or JSON
 * config, then print the clock summary for that subsystem.
 */

#include <stdio.h>
#include <string.h>

#include "summary.h"

struct summary_cli {
    const char *subsystem;
    const char *data_path;
};

static void summary_usage(const char *argv0)
{
    printf("Usage:\r\n");
    printf("  %s --subsystem <name> --data <file.bin>\r\n", argv0);
    printf("  %s --data <file.json>\r\n", argv0);
    printf("\r\n");
    printf("Options:\r\n");
    printf("  --subsystem <name>   Target CMU block for binary dumps (see the JSON examples)\r\n");
    printf("  --data <path>        Binary SFR dump or JSON clock configuration\r\n");
    printf("\r\n");
    printf("Binary: --subsystem is required.\r\n");
    printf("JSON:   subsystem field in the file is required; do not pass --subsystem.\r\n");
    printf("\r\n");
    printf("Example:\r\n");
    printf("  %s --subsystem main --data main.bin\r\n", argv0);
    printf("  %s --data per_node_config.json\r\n", argv0);
    printf("  %s --data rate_config.json\r\n", argv0);
}

static int summary_parse_args(int argc, char **argv, struct summary_cli *cli)
{
    const char *arg;
    int argi = 1;
    int ok = 1;

    cli->subsystem = NULL;
    cli->data_path = NULL;

    while (argi < argc && ok) {
        arg = argv[argi];

        if ((argi + 1) < argc && !strcmp(arg, "--subsystem")) {
            cli->subsystem = argv[argi + 1];
            argi += 2;
        } else if (!strncmp(arg, "--subsystem=", 12)) {
            cli->subsystem = &arg[12];
            argi += 1;
        } else if ((argi + 1) < argc && !strcmp(arg, "--data")) {
            cli->data_path = argv[argi + 1];
            argi += 2;
        } else if (!strncmp(arg, "--data=", 7)) {
            cli->data_path = &arg[7];
            argi += 1;
        } else {
            printf("error: unknown option '%s'\r\n", arg);
            ok = 0;
        }
    }

    if (ok && !cli->data_path) {
        printf("error: --data is required\r\n");
        ok = 0;
    }

    return ok;
}

static int summary_show(const char *title, enum ckc_sfr_block_id block_id)
{
    int ret;

    ckc_app_init();
    ret = ckc_show_clock_summary(title, block_id);
    if (ret) {
        printf("error: ckc_show_clock_summary failed (%d)\r\n", ret);
        return 1;
    }

    return 0;
}

static int summary_run_json(const struct summary_cli *cli, const char *argv0)
{
    enum ckc_sfr_block_id block_id = (enum ckc_sfr_block_id)0;
    const char *title = NULL;
    int ret;

    if (cli->subsystem) {
        printf("error: --subsystem must not be used with JSON data\r\n");
        summary_usage(argv0);
        return 1;
    }

    ret = summary_load_json(cli->data_path, &block_id, &title);
    if (ret) {
        printf("error: failed to load json (%d)\r\n", ret);
        return 1;
    }

    return summary_show(title, block_id);
}

static int summary_run_bin(const struct summary_cli *cli, const char *argv0)
{
    enum ckc_sfr_block_id block_id = (enum ckc_sfr_block_id)0;
    int ret;

    if (!cli->subsystem) {
        printf("error: --subsystem is required for binary data\r\n");
        summary_usage(argv0);
        return 1;
    }
    if (ckc_app_lookup_sfr_block(cli->subsystem, &block_id)) {
        printf("error: unknown subsystem '%s'\r\n", cli->subsystem);
        summary_usage(argv0);
        return 1;
    }

    ret = summary_load_bin(cli->data_path, block_id);
    if (ret) {
        printf("error: failed to load binary (%d)\r\n", ret);
        return 1;
    }

    return summary_show(ckc_app_sfr_block_title(block_id), block_id);
}

int main(int argc, char **argv)
{
    struct summary_cli cli;
    int ret;
    uint32_t num_nodes = 0;

    ckc_init();

    if (argc == 2 &&
        (!strcmp(argv[1], "-h") || !strcmp(argv[1], "--help") || !strcmp(argv[1], "help"))) {
        summary_usage(argv[0]);
        return 0;
    }

    ret = ckc_get_num_nodes(&num_nodes);
    if (ret) {
        printf("error: ckc host tool support not available (%d)\r\n", ret);
        return 1;
    }

    if (!summary_parse_args(argc, argv, &cli)) {
        summary_usage(argv[0]);
        return 1;
    }

    return summary_path_is_json(cli.data_path) ? summary_run_json(&cli, argv[0])
                                               : summary_run_bin(&cli, argv[0]);
}
