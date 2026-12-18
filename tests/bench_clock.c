#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int cmp_double(const void *a, const void *b) {
    double da = *(const double *)a;
    double db = *(const double *)b;
    return (da > db) - (da < db);
}

static double percentile(const double *sorted, size_t n, double pct) {
    if (n == 0) {
        return 0.0;
    }
    double idx = (pct / 100.0) * (double)(n - 1);
    size_t lo = (size_t)idx;
    size_t hi = (lo + 1 < n) ? lo + 1 : lo;
    double frac = idx - (double)lo;
    return sorted[lo] + frac * (sorted[hi] - sorted[lo]);
}

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "Usage: %s <iterations> <cmd> [args...]\n", argv[0]);
        return 1;
    }

    long iters_l = strtol(argv[1], NULL, 10);
    if (iters_l <= 0 || iters_l > 10000) {
        fprintf(stderr, "Invalid iterations: %s\n", argv[1]);
        return 1;
    }
    size_t iters = (size_t)iters_l;

    double *samples_ms = calloc(iters, sizeof(double));
    if (samples_ms == NULL) {
        perror("calloc");
        return 1;
    }

    for (size_t i = 0; i < iters; i++) {
        struct timespec t0, t1;
        clock_gettime(CLOCK_MONOTONIC, &t0);

        pid_t pid = fork();
        if (pid < 0) {
            perror("fork");
            free(samples_ms);
            return 1;
        }
        if (pid == 0) {
            execvp(argv[2], &argv[2]);
            _exit(127);
        }

        int status = 0;
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
        }
        clock_gettime(CLOCK_MONOTONIC, &t1);

        if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
            fprintf(stderr, "Iteration %zu failed (status=%d)\n", i, status);
            free(samples_ms);
            return 1;
        }

        double dt_ns = (double)(t1.tv_sec - t0.tv_sec) * 1e9 +
                       (double)(t1.tv_nsec - t0.tv_nsec);
        samples_ms[i] = dt_ns / 1e6;
    }

    qsort(samples_ms, iters, sizeof(double), cmp_double);

    printf("runs=%zu min=%.2fms p50=%.2fms p95=%.2fms p99=%.2fms max=%.2fms\n",
           iters,
           samples_ms[0],
           percentile(samples_ms, iters, 50.0),
           percentile(samples_ms, iters, 95.0),
           percentile(samples_ms, iters, 99.0),
           samples_ms[iters - 1]);

    free(samples_ms);
    return 0;
}
