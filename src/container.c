#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "cbox.h"
#include "cgroup.h"
#include "fs.h"

#include <errno.h>
#include <fcntl.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

typedef struct {
    const container_config_t *cfg;
    int sync_pipe[2];
} child_ctx_t;

static int wait_for_parent_ready(int read_fd) {
    char ch = '\0';
    ssize_t n;
    do {
        n = read(read_fd, &ch, 1);
    } while (n < 0 && errno == EINTR);

    if (n != 1 || ch != 'R') {
        /* EOF (n == 0) means parent died or aborted before signaling ready. */
        return -1;
    }
    return 0;
}

static int sanitize_environment(const char *saved_term) {
    if (clearenv() != 0) {
        perror("cbox: clearenv");
        return -1;
    }
    if (setenv("PATH", "/bin:/usr/bin:/sbin:/usr/sbin", 1) != 0 ||
        setenv("HOME", "/root", 1) != 0) {
        perror("cbox: setenv");
        return -1;
    }
    if (saved_term != NULL && *saved_term != '\0') {
        if (setenv("TERM", saved_term, 1) != 0) {
            perror("cbox: setenv TERM");
            return -1;
        }
    }
    return 0;
}

static int child_entry(void *arg) {
    child_ctx_t *ctx = (child_ctx_t *)arg;
    const container_config_t *cfg = ctx->cfg;

    close(ctx->sync_pipe[1]);

    if (wait_for_parent_ready(ctx->sync_pipe[0]) != 0) {
        close(ctx->sync_pipe[0]);
        _exit(1);
    }
    close(ctx->sync_pipe[0]);

    if (sethostname(cfg->hostname, strlen(cfg->hostname)) != 0) {
        fprintf(stderr, "cbox: sethostname('%s') failed: %s\n",
                cfg->hostname, strerror(errno));
        _exit(1);
    }

    if (cbox_fs_setup(cfg->rootfs) != 0) {
        _exit(1);
    }

    const char *term_env = getenv("TERM");
    char saved_term[64];
    saved_term[0] = '\0';
    if (term_env != NULL) {
        snprintf(saved_term, sizeof(saved_term), "%s", term_env);
    }

    if (sanitize_environment(saved_term[0] != '\0' ? saved_term : NULL) != 0) {
        _exit(1);
    }

    execvp(cfg->cmd_argv[0], cfg->cmd_argv);

    int saved_errno = errno;
    fprintf(stderr, "cbox: execvp('%s') failed: %s\n",
            cfg->cmd_argv[0], strerror(saved_errno));
    _exit((saved_errno == EACCES || saved_errno == EISDIR) ? 126 : 127);
}

static size_t get_page_size_aligned(void) {
    long ps = sysconf(_SC_PAGESIZE);
    return (ps > 0) ? (size_t)ps : 4096UL;
}

int cbox_container_run(const container_config_t *cfg) {
    if (cfg == NULL || cfg->cmd_argv == NULL || cfg->cmd_argc <= 0) {
        return 1;
    }

    size_t page_size = get_page_size_aligned();
    size_t total_stack = page_size + CBOX_STACK_SIZE;

    char *stack_mem = mmap(NULL, total_stack, PROT_READ | PROT_WRITE,
                           MAP_PRIVATE | MAP_ANONYMOUS | MAP_STACK, -1, 0);
    if (stack_mem == MAP_FAILED) {
        perror("cbox: mmap child stack");
        return 1;
    }

    /* Guard page at the bottom of the downward-growing stack. */
    if (mprotect(stack_mem, page_size, PROT_NONE) != 0) {
        perror("cbox: mprotect guard page");
        munmap(stack_mem, total_stack);
        return 1;
    }

    child_ctx_t ctx;
    ctx.cfg = cfg;
    if (pipe2(ctx.sync_pipe, O_CLOEXEC) != 0) {
        perror("cbox: pipe2");
        munmap(stack_mem, total_stack);
        return 1;
    }

    void *stack_top = stack_mem + total_stack;
    int clone_flags = CLONE_NEWPID | CLONE_NEWUTS | CLONE_NEWNS | SIGCHLD;

    pid_t child_pid = clone(child_entry, stack_top, clone_flags, &ctx);
    if (child_pid < 0) {
        fprintf(stderr, "cbox: clone() failed: %s (are you running as root / CAP_SYS_ADMIN?)\n",
                strerror(errno));
        close(ctx.sync_pipe[0]);
        close(ctx.sync_pipe[1]);
        munmap(stack_mem, total_stack);
        return 1;
    }

    close(ctx.sync_pipe[0]);

    cgroup_handle_t cg;
    memset(&cg, 0, sizeof(cg));

    if (cbox_cgroup_create(&cg, child_pid, cfg) != 0) {
        fprintf(stderr, "cbox: cgroup setup failed; aborting container\n");
        close(ctx.sync_pipe[1]);
        kill(child_pid, SIGKILL);
        int dummy_code = 1;
        int dummy_sig = 0;
        (void)cbox_signals_wait_child(child_pid, &dummy_code, &dummy_sig);
        cbox_cgroup_destroy(&cg);
        munmap(stack_mem, total_stack);
        return 1;
    }

    if (cbox_signals_init(child_pid) != 0) {
        fprintf(stderr, "cbox: warning: failed to install signal handlers\n");
    }

    /* Release the child only after cgroup limits and PID enrollment succeed. */
    const char ready_byte = 'R';
    ssize_t wn;
    do {
        wn = write(ctx.sync_pipe[1], &ready_byte, 1);
    } while (wn < 0 && errno == EINTR);

    int write_err = (wn != 1) ? errno : 0;
    close(ctx.sync_pipe[1]);

    if (write_err != 0) {
        fprintf(stderr, "cbox: failed to signal child ready: %s\n", strerror(write_err));
        kill(child_pid, SIGKILL);
    }

    int exit_code = 1;
    int term_sig = 0;
    if (cbox_signals_wait_child(child_pid, &exit_code, &term_sig) != 0) {
        exit_code = 1;
    }

    if (term_sig == SIGKILL && cbox_cgroup_check_oom(&cg)) {
        fprintf(stderr, "cbox: container killed by kernel OOM killer (memory limit: %zu bytes)\n",
                cfg->memory_max_bytes);
    }

    cbox_signals_clear_child();
    cbox_cgroup_destroy(&cg);
    munmap(stack_mem, total_stack);

    return exit_code;
}
