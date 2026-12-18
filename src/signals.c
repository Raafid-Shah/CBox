#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "cbox.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>

static volatile sig_atomic_t g_child_pid = -1;

static void forward_signal_handler(int sig) {
    pid_t pid = (pid_t)g_child_pid;
    if (pid > 0) {
        /* kill() is async-signal-safe per POSIX.1-2008. */
        (void)kill(pid, sig);
    }
}

int cbox_signals_init(pid_t child_pid) {
    g_child_pid = (sig_atomic_t)child_pid;

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = forward_signal_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;

    if (sigaction(SIGINT, &sa, NULL) != 0) {
        return -1;
    }
    if (sigaction(SIGTERM, &sa, NULL) != 0) {
        return -1;
    }
    return 0;
}

void cbox_signals_clear_child(void) {
    g_child_pid = -1;
}

int cbox_signals_wait_child(pid_t child_pid, int *out_exit_code, int *out_term_sig) {
    if (out_exit_code == NULL || out_term_sig == NULL) {
        return -1;
    }

    int status = 0;
    pid_t wp;
    do {
        wp = waitpid(child_pid, &status, 0);
    } while (wp < 0 && errno == EINTR);

    if (wp < 0) {
        fprintf(stderr, "cbox: waitpid(%ld) failed: %s\n",
                (long)child_pid, strerror(errno));
        return -1;
    }

    if (WIFEXITED(status)) {
        *out_exit_code = WEXITSTATUS(status);
        *out_term_sig = 0;
    } else if (WIFSIGNALED(status)) {
        int sig = WTERMSIG(status);
        *out_exit_code = 128 + sig;
        *out_term_sig = sig;
    } else {
        *out_exit_code = 1;
        *out_term_sig = 0;
    }

    return 0;
}
