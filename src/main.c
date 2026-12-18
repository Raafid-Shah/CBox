#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "cbox.h"

#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef CBOX_NO_MAIN
static void print_usage(const char *prog) {
    fprintf(stderr,
            "Usage:\n"
            "  %s run [OPTIONS] [--] <command> [args...]\n"
            "  %s --help | --version\n\n"
            "Options:\n"
            "  --rootfs <path>     Container root filesystem (default: %s)\n"
            "  --hostname <name>   Container hostname (default: %s)\n"
            "  --memory <limit>    Memory ceiling, e.g. 64M, 128M (default: %s)\n"
            "  --pids <count>      Max processes/threads (default: %u)\n"
            "  --cpu <percent>     CPU quota %% of one core, 1-1000 (default: %u)\n",
            prog, prog, CBOX_DEFAULT_ROOTFS, CBOX_DEFAULT_HOSTNAME,
            CBOX_DEFAULT_MEMORY_STR, CBOX_DEFAULT_PIDS_MAX, CBOX_DEFAULT_CPU_PCT);
}
#endif

void cbox_config_init(container_config_t *cfg) {
    memset(cfg, 0, sizeof(*cfg));
    snprintf(cfg->rootfs, sizeof(cfg->rootfs), "%s", CBOX_DEFAULT_ROOTFS);
    snprintf(cfg->hostname, sizeof(cfg->hostname), "%s", CBOX_DEFAULT_HOSTNAME);
    cfg->memory_max_bytes = CBOX_DEFAULT_MEMORY_BYTES;
    cfg->pids_max = CBOX_DEFAULT_PIDS_MAX;
    cfg->cpu_pct = CBOX_DEFAULT_CPU_PCT;
    cfg->cmd_argv = NULL;
    cfg->cmd_argc = 0;
}

int cbox_parse_memory(const char *str, size_t *out_bytes) {
    if (str == NULL || *str == '\0' || out_bytes == NULL) {
        return -1;
    }
    if (str[0] == '-') {
        return -1;
    }

    errno = 0;
    char *endptr = NULL;
    unsigned long long val = strtoull(str, &endptr, 10);
    if (errno != 0 || endptr == str || val == 0ULL) {
        return -1;
    }

    unsigned long long mult = 1ULL;
    if (*endptr != '\0') {
        if (endptr[1] != '\0') {
            return -1;
        }
        switch (*endptr) {
        case 'k':
        case 'K':
            mult = 1024ULL;
            break;
        case 'm':
        case 'M':
            mult = 1024ULL * 1024ULL;
            break;
        case 'g':
        case 'G':
            mult = 1024ULL * 1024ULL * 1024ULL;
            break;
        default:
            return -1;
        }
    }

    if (val > (unsigned long long)SIZE_MAX / mult) {
        return -1;
    }

    *out_bytes = (size_t)(val * mult);
    return 0;
}

int cbox_parse_uint(const char *str, unsigned int min_val, unsigned int max_val,
                    unsigned int *out_val) {
    if (str == NULL || *str == '\0' || out_val == NULL || str[0] == '-') {
        return -1;
    }

    errno = 0;
    char *endptr = NULL;
    unsigned long val = strtoul(str, &endptr, 10);
    if (errno != 0 || endptr == str || *endptr != '\0') {
        return -1;
    }
    if (val < min_val || val > max_val) {
        return -1;
    }

    *out_val = (unsigned int)val;
    return 0;
}

static int copy_str_checked(char *dst, size_t dst_size, const char *src, const char *label) {
    if (src == NULL || *src == '\0') {
        fprintf(stderr, "cbox: %s cannot be empty\n", label);
        return -1;
    }
    size_t len = strlen(src);
    if (len >= dst_size) {
        fprintf(stderr, "cbox: %s exceeds max length (%zu)\n", label, dst_size - 1);
        return -1;
    }
    memcpy(dst, src, len + 1);
    return 0;
}

static int apply_option(container_config_t *cfg, const char *opt, const char *val) {
    if (strcmp(opt, "--rootfs") == 0) {
        return copy_str_checked(cfg->rootfs, sizeof(cfg->rootfs), val, "rootfs");
    }
    if (strcmp(opt, "--hostname") == 0) {
        return copy_str_checked(cfg->hostname, sizeof(cfg->hostname), val, "hostname");
    }
    if (strcmp(opt, "--memory") == 0) {
        if (cbox_parse_memory(val, &cfg->memory_max_bytes) != 0) {
            fprintf(stderr, "cbox: invalid --memory value '%s' (expected e.g. 64M, 1G)\n", val);
            return -1;
        }
        return 0;
    }
    if (strcmp(opt, "--pids") == 0) {
        if (cbox_parse_uint(val, 1U, 1000000U, &cfg->pids_max) != 0) {
            fprintf(stderr, "cbox: invalid --pids value '%s'\n", val);
            return -1;
        }
        return 0;
    }
    if (strcmp(opt, "--cpu") == 0) {
        if (cbox_parse_uint(val, 1U, 1000U, &cfg->cpu_pct) != 0) {
            fprintf(stderr, "cbox: invalid --cpu value '%s' (expected 1-1000)\n", val);
            return -1;
        }
        return 0;
    }

    fprintf(stderr, "cbox: unknown option '%s'\n", opt);
    return -1;
}

int cbox_parse_args(int argc, char **argv, container_config_t *cfg, bool *show_help,
                    bool *show_version) {
    if (cfg == NULL || show_help == NULL || show_version == NULL) {
        return -1;
    }

    *show_help = false;
    *show_version = false;
    cbox_config_init(cfg);

    if (argc < 2) {
        return -1;
    }

    if (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0) {
        *show_help = true;
        return 0;
    }
    if (strcmp(argv[1], "--version") == 0 || strcmp(argv[1], "-v") == 0) {
        *show_version = true;
        return 0;
    }
    if (strcmp(argv[1], "run") != 0) {
        fprintf(stderr, "cbox: unknown subcommand '%s' (expected 'run')\n", argv[1]);
        return -1;
    }

    int i = 2;
    while (i < argc) {
        const char *arg = argv[i];
        if (strcmp(arg, "--help") == 0 || strcmp(arg, "-h") == 0) {
            *show_help = true;
            return 0;
        }
        if (strcmp(arg, "--") == 0) {
            i++;
            break;
        }
        if (arg[0] != '-') {
            break;
        }

        const char *eq = strchr(arg, '=');
        if (eq != NULL) {
            size_t opt_len = (size_t)(eq - arg);
            char opt_buf[32];
            if (opt_len >= sizeof(opt_buf)) {
                fprintf(stderr, "cbox: unknown option '%s'\n", arg);
                return -1;
            }
            memcpy(opt_buf, arg, opt_len);
            opt_buf[opt_len] = '\0';
            if (apply_option(cfg, opt_buf, eq + 1) != 0) {
                return -1;
            }
            i++;
        } else {
            if (i + 1 >= argc) {
                fprintf(stderr, "cbox: option '%s' requires a value\n", arg);
                return -1;
            }
            if (apply_option(cfg, arg, argv[i + 1]) != 0) {
                return -1;
            }
            i += 2;
        }
    }

    if (i >= argc) {
        fprintf(stderr, "cbox: missing container command after 'run'\n");
        return -1;
    }

    cfg->cmd_argv = &argv[i];
    cfg->cmd_argc = argc - i;
    return 0;
}

#ifndef CBOX_NO_MAIN
int main(int argc, char **argv) {
    container_config_t cfg;
    bool show_help = false;
    bool show_version = false;

    if (cbox_parse_args(argc, argv, &cfg, &show_help, &show_version) != 0) {
        print_usage(argc > 0 ? argv[0] : "cbox");
        return 1;
    }
    if (show_help) {
        print_usage(argv[0]);
        return 0;
    }
    if (show_version) {
        printf("cbox %s\n", CBOX_VERSION);
        return 0;
    }

    return cbox_container_run(&cfg);
}
#endif
