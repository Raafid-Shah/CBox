#ifndef CBOX_H
#define CBOX_H

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

#define CBOX_VERSION "0.1.0"

#define CBOX_DEFAULT_ROOTFS "./rootfs"
#define CBOX_DEFAULT_HOSTNAME "cbox"
#define CBOX_DEFAULT_MEMORY_STR "64M"
#define CBOX_DEFAULT_MEMORY_BYTES (64UL * 1024UL * 1024UL)
#define CBOX_DEFAULT_PIDS_MAX 32U
#define CBOX_DEFAULT_CPU_PCT 50U

#define CBOX_STACK_SIZE (1024UL * 1024UL)
#define CBOX_HOSTNAME_MAX 64
#define CBOX_PATH_MAX 2048

typedef struct {
    char rootfs[CBOX_PATH_MAX];
    char hostname[CBOX_HOSTNAME_MAX];
    size_t memory_max_bytes;
    unsigned int pids_max;
    unsigned int cpu_pct;
    char **cmd_argv;
    int cmd_argc;
} container_config_t;

/* CLI parsing and unit-testable utilities (src/main.c) */
void cbox_config_init(container_config_t *cfg);
int cbox_parse_args(int argc, char **argv, container_config_t *cfg, bool *show_help,
                    bool *show_version);
int cbox_parse_memory(const char *str, size_t *out_bytes);
int cbox_parse_uint(const char *str, unsigned int min_val, unsigned int max_val,
                    unsigned int *out_val);

/* Container lifecycle (src/container.c) */
int cbox_container_run(const container_config_t *cfg);

/* Signal handling and child reaping (src/signals.c) */
int cbox_signals_init(pid_t child_pid);
void cbox_signals_clear_child(void);
int cbox_signals_wait_child(pid_t child_pid, int *out_exit_code, int *out_term_sig);

#endif /* CBOX_H */
