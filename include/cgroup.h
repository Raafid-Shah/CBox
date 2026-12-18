#ifndef CBOX_CGROUP_H
#define CBOX_CGROUP_H

#include "cbox.h"

#include <stdbool.h>
#include <sys/types.h>

#define CBOX_CGROUP_ROOT "/sys/fs/cgroup"
#define CBOX_CGROUP_SLICE "/sys/fs/cgroup/cbox"
#define CBOX_CGROUP_PATH_MAX 512

typedef struct {
    char path[CBOX_CGROUP_PATH_MAX];
    pid_t pid;
    bool created;
} cgroup_handle_t;

int cbox_cgroup_format_path(char *buf, size_t buf_size, pid_t pid);
int cbox_cgroup_create(cgroup_handle_t *cg, pid_t pid, const container_config_t *cfg);
bool cbox_cgroup_check_oom(const cgroup_handle_t *cg);
int cbox_cgroup_destroy(cgroup_handle_t *cg);

#endif /* CBOX_CGROUP_H */
