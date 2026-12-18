#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "cbox.h"
#include "cgroup.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_memory_parser(void) {
    size_t bytes = 0;

    assert(cbox_parse_memory("64M", &bytes) == 0);
    assert(bytes == 64UL * 1024UL * 1024UL);

    assert(cbox_parse_memory("128k", &bytes) == 0);
    assert(bytes == 128UL * 1024UL);

    assert(cbox_parse_memory("1G", &bytes) == 0);
    assert(bytes == 1024UL * 1024UL * 1024UL);

    assert(cbox_parse_memory("4096", &bytes) == 0);
    assert(bytes == 4096UL);

    assert(cbox_parse_memory("0", &bytes) != 0);
    assert(cbox_parse_memory("-10M", &bytes) != 0);
    assert(cbox_parse_memory("64MB", &bytes) != 0);
    assert(cbox_parse_memory("", &bytes) != 0);
    assert(cbox_parse_memory(NULL, &bytes) != 0);
}

static void test_uint_parser(void) {
    unsigned int val = 0;

    assert(cbox_parse_uint("32", 1U, 1000U, &val) == 0);
    assert(val == 32U);

    assert(cbox_parse_uint("0", 1U, 1000U, &val) != 0);
    assert(cbox_parse_uint("1001", 1U, 1000U, &val) != 0);
    assert(cbox_parse_uint("-5", 1U, 1000U, &val) != 0);
    assert(cbox_parse_uint("12abc", 1U, 1000U, &val) != 0);
}

static void test_cli_parser(void) {
    container_config_t cfg;
    bool help = false;
    bool ver = false;

    char *argv1[] = {"cbox", "run", "/bin/sh", "-c", "echo $$"};
    assert(cbox_parse_args((int)(sizeof(argv1) / sizeof(argv1[0])), argv1, &cfg, &help, &ver) == 0);
    assert(!help && !ver);
    assert(strcmp(cfg.rootfs, CBOX_DEFAULT_ROOTFS) == 0);
    assert(strcmp(cfg.hostname, CBOX_DEFAULT_HOSTNAME) == 0);
    assert(cfg.memory_max_bytes == CBOX_DEFAULT_MEMORY_BYTES);
    assert(cfg.cmd_argc == 3);
    assert(strcmp(cfg.cmd_argv[0], "/bin/sh") == 0);
    assert(strcmp(cfg.cmd_argv[1], "-c") == 0);

    char *argv2[] = {
        "cbox", "run", "--rootfs", "/tmp/alpine", "--hostname=box1",
        "--memory", "128M", "--pids", "16", "--cpu", "75", "--", "/bin/true"
    };
    assert(cbox_parse_args((int)(sizeof(argv2) / sizeof(argv2[0])), argv2, &cfg, &help, &ver) == 0);
    assert(strcmp(cfg.rootfs, "/tmp/alpine") == 0);
    assert(strcmp(cfg.hostname, "box1") == 0);
    assert(cfg.memory_max_bytes == 128UL * 1024UL * 1024UL);
    assert(cfg.pids_max == 16U);
    assert(cfg.cpu_pct == 75U);
    assert(cfg.cmd_argc == 1);
    assert(strcmp(cfg.cmd_argv[0], "/bin/true") == 0);

    char *argv_help[] = {"cbox", "--help"};
    assert(cbox_parse_args((int)(sizeof(argv_help) / sizeof(argv_help[0])), argv_help, &cfg, &help, &ver) == 0);
    assert(help && !ver);

    char *argv_ver[] = {"cbox", "--version"};
    assert(cbox_parse_args((int)(sizeof(argv_ver) / sizeof(argv_ver[0])), argv_ver, &cfg, &help, &ver) == 0);
    assert(!help && ver);

    char *argv_bad[] = {"cbox", "run"};
    assert(cbox_parse_args((int)(sizeof(argv_bad) / sizeof(argv_bad[0])), argv_bad, &cfg, &help, &ver) != 0);

    char *argv_bad_cmd[] = {"cbox", "exec", "/bin/sh"};
    assert(cbox_parse_args((int)(sizeof(argv_bad_cmd) / sizeof(argv_bad_cmd[0])), argv_bad_cmd, &cfg, &help, &ver) != 0);
}

static void test_cgroup_path_format(void) {
    char buf[CBOX_CGROUP_PATH_MAX];
    assert(cbox_cgroup_format_path(buf, sizeof(buf), 12345) == 0);
    assert(strcmp(buf, "/sys/fs/cgroup/cbox/cbox_12345") == 0);
    assert(cbox_cgroup_format_path(buf, sizeof(buf), 0) != 0);
    assert(cbox_cgroup_format_path(buf, 8, 12345) != 0);
}

int main(void) {
    test_memory_parser();
    test_uint_parser();
    test_cli_parser();
    test_cgroup_path_format();
    printf("All cbox unit tests passed.\n");
    return 0;
}
