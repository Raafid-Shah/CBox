#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "cgroup.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int write_cgroup_file(const char *path, const char *data, size_t len) {
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) {
        return -1;
    }

    size_t written = 0;
    while (written < len) {
        ssize_t n = write(fd, data + written, len - written);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            int saved = errno;
            close(fd);
            errno = saved;
            return -1;
        }
        written += (size_t)n;
    }

    if (close(fd) != 0) {
        return -1;
    }
    return 0;
}

static int write_cgroup_str(const char *dir, const char *filename, const char *val) {
    char path[CBOX_CGROUP_PATH_MAX + 64];
    int n = snprintf(path, sizeof(path), "%s/%s", dir, filename);
    if (n < 0 || (size_t)n >= sizeof(path)) {
        errno = ENAMETOOLONG;
        return -1;
    }
    return write_cgroup_file(path, val, strlen(val));
}

static int ensure_dir(const char *path) {
    if (mkdir(path, 0755) != 0 && errno != EEXIST) {
        return -1;
    }
    return 0;
}

static int enable_subtree_controllers(const char *dir) {
    /* Try enabling all three controllers in one write to minimize syscalls. */
    if (write_cgroup_str(dir, "cgroup.subtree_control", "+memory +pids +cpu") == 0) {
        return 0;
    }

    /* Fall back per-controller in case one is already enabled or unavailable. */
    static const char *const ctrls[] = {"+memory", "+pids", "+cpu"};
    int rc = 0;
    for (size_t i = 0; i < sizeof(ctrls) / sizeof(ctrls[0]); i++) {
        if (write_cgroup_str(dir, "cgroup.subtree_control", ctrls[i]) != 0) {
            if (errno != EBUSY && errno != ENOENT) {
                rc = -1;
            }
        }
    }
    return rc;
}

int cbox_cgroup_format_path(char *buf, size_t buf_size, pid_t pid) {
    if (buf == NULL || buf_size == 0 || pid <= 0) {
        return -1;
    }
    int n = snprintf(buf, buf_size, "%s/cbox_%ld", CBOX_CGROUP_SLICE, (long)pid);
    if (n < 0 || (size_t)n >= buf_size) {
        return -1;
    }
    return 0;
}

int cbox_cgroup_create(cgroup_handle_t *cg, pid_t pid, const container_config_t *cfg) {
    if (cg == NULL || cfg == NULL || pid <= 0) {
        return -1;
    }

    memset(cg, 0, sizeof(*cg));
    cg->pid = pid;

    if (cbox_cgroup_format_path(cg->path, sizeof(cg->path), pid) != 0) {
        fprintf(stderr, "cbox: cgroup path too long\n");
        return -1;
    }

    if (ensure_dir(CBOX_CGROUP_SLICE) != 0) {
        fprintf(stderr, "cbox: mkdir('%s') failed: %s\n",
                CBOX_CGROUP_SLICE, strerror(errno));
        return -1;
    }

    if (enable_subtree_controllers(CBOX_CGROUP_ROOT) != 0) {
        fprintf(stderr, "cbox: failed enabling cgroup controllers in %s: %s\n",
                CBOX_CGROUP_ROOT, strerror(errno));
        return -1;
    }
    if (enable_subtree_controllers(CBOX_CGROUP_SLICE) != 0) {
        fprintf(stderr, "cbox: failed enabling cgroup controllers in %s: %s\n",
                CBOX_CGROUP_SLICE, strerror(errno));
        return -1;
    }

    if (mkdir(cg->path, 0755) != 0 && errno != EEXIST) {
        fprintf(stderr, "cbox: mkdir('%s') failed: %s\n", cg->path, strerror(errno));
        return -1;
    }
    cg->created = true;

    char buf[64];

    snprintf(buf, sizeof(buf), "%zu", cfg->memory_max_bytes);
    if (write_cgroup_str(cg->path, "memory.max", buf) != 0) {
        fprintf(stderr, "cbox: write memory.max failed: %s\n", strerror(errno));
        return -1;
    }

    /* Disable swap so OOM tests deterministically trigger SIGKILL instead of swapping. */
    if (write_cgroup_str(cg->path, "memory.swap.max", "0") != 0 && errno != ENOENT) {
        fprintf(stderr, "cbox: warning: write memory.swap.max failed: %s\n", strerror(errno));
    }

    snprintf(buf, sizeof(buf), "%u", cfg->pids_max);
    if (write_cgroup_str(cg->path, "pids.max", buf) != 0) {
        fprintf(stderr, "cbox: write pids.max failed: %s\n", strerror(errno));
        return -1;
    }

    unsigned long period_us = 100000UL;
    unsigned long quota_us = (unsigned long)cfg->cpu_pct * 1000UL;
    snprintf(buf, sizeof(buf), "%lu %lu", quota_us, period_us);
    if (write_cgroup_str(cg->path, "cpu.max", buf) != 0) {
        fprintf(stderr, "cbox: write cpu.max failed: %s\n", strerror(errno));
        return -1;
    }

    snprintf(buf, sizeof(buf), "%ld", (long)pid);
    if (write_cgroup_str(cg->path, "cgroup.procs", buf) != 0) {
        fprintf(stderr, "cbox: write cgroup.procs failed: %s\n", strerror(errno));
        return -1;
    }

    return 0;
}

bool cbox_cgroup_check_oom(const cgroup_handle_t *cg) {
    if (cg == NULL || !cg->created) {
        return false;
    }

    char path[CBOX_CGROUP_PATH_MAX + 64];
    int n = snprintf(path, sizeof(path), "%s/memory.events", cg->path);
    if (n < 0 || (size_t)n >= sizeof(path)) {
        return false;
    }

    FILE *fp = fopen(path, "re");
    if (fp == NULL) {
        return false;
    }

    char line[128];
    bool oom_killed = false;
    while (fgets(line, sizeof(line), fp) != NULL) {
        unsigned long long count = 0;
        if (sscanf(line, "oom_kill %llu", &count) == 1 && count > 0ULL) {
            oom_killed = true;
            break;
        }
    }

    fclose(fp);
    return oom_killed;
}

int cbox_cgroup_destroy(cgroup_handle_t *cg) {
    if (cg == NULL || !cg->created) {
        return 0;
    }

    /* cgroup.kill (Linux >= 5.14) atomically kills any lingering descendants. */
    if (write_cgroup_str(cg->path, "cgroup.kill", "1") != 0 && errno != ENOENT) {
        if (cg->pid > 0) {
            kill(cg->pid, SIGKILL);
        }
    }

    int rc = -1;
    for (int attempt = 0; attempt < 10; attempt++) {
        if (rmdir(cg->path) == 0 || errno == ENOENT) {
            rc = 0;
            break;
        }
        if (errno != EBUSY) {
            break;
        }
        struct timespec ts = {0, 5L * 1000L * 1000L}; /* 5 ms */
        nanosleep(&ts, NULL);
    }

    if (rc != 0) {
        fprintf(stderr, "cbox: warning: rmdir('%s') failed: %s\n",
                cg->path, strerror(errno));
    }

    cg->created = false;
    return rc;
}
