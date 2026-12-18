#include <stdio.h>
#include <stdlib.h>

/* Allocates and faults 100 MiB of anonymous memory to trigger cgroup OOM kill. */
int main(void) {
    const size_t total_mb = 100UL;
    const size_t chunk = 1024UL * 1024UL;
    const size_t page = 4096UL;

    for (size_t m = 0; m < total_mb; m++) {
        volatile char *buf = malloc(chunk);
        if (buf == NULL) {
            perror("malloc");
            return 1;
        }
        for (size_t off = 0; off < chunk; off += page) {
            buf[off] = (char)(m & 0xFF);
        }
    }

    printf("allocated %zuM without OOM\n", total_mb);
    return 0;
}
