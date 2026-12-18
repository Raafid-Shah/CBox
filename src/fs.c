#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "fs.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <unistd.h>

typedef struct {
    const char *path;
    mode_t mode;
    unsigned int major_num;
    unsigned int minor_num;
} dev_node_spec_t;

static int pivot_root_syscall(const char *new_root, const char *put_old) {
    return (int)syscall(SYS_pivot_root, new_root, put_old);
}

static int ensure_dir_mode(const char *path, mode_t mode) {
    if (mkdir(path, mode) != 0 && errno != EEXIST) {
        fprintf(stderr, "cbox: mkdir('%s') failed: %s\n", path, strerror(errno));
        return -1;
    }
    return 0;
}

static int setup_minimal_dev(void) {
    static const dev_node_spec_t nodes[] = {
        {"/dev/null", S_IFCHR | 0666, 1, 3},
        {"/dev/zero", S_IFCHR | 0666, 1, 5},
        {"/dev/full", S_IFCHR | 0666, 1, 7},
        {"/dev/random", S_IFCHR | 0666, 1, 8},
        {"/dev/urandom", S_IFCHR | 0666, 1, 9},
        {"/dev/tty", S_IFCHR | 0666, 5, 0},
    };

    if (ensure_dir_mode("/dev", 0755) != 0) {
        return -1;
    }

    if (mount("tmpfs", "/dev", "tmpfs", MS_NOSUID | MS_STRICTATIME, "mode=755") != 0) {
        fprintf(stderr, "cbox: mount tmpfs /dev failed: %s\n", strerror(errno));
        return -1;
    }

    mode_t old_umask = umask(0);
    for (size_t i = 0; i < sizeof(nodes) / sizeof(nodes[0]); i++) {
        dev_t dev = makedev(nodes[i].major_num, nodes[i].minor_num);
        if (mknod(nodes[i].path, nodes[i].mode, dev) != 0 && errno != EEXIST) {
            int saved = errno;
            umask(old_umask);
            fprintf(stderr, "cbox: mknod('%s') failed: %s\n",
                    nodes[i].path, strerror(saved));
            return -1;
        }
    }
    umask(old_umask);

    if (symlink("/proc/self/fd", "/dev/fd") != 0 && errno != EEXIST) {
        fprintf(stderr, "cbox: symlink /dev/fd failed: %s\n", strerror(errno));
        return -1;
    }
    return 0;
}

int cbox_fs_setup(const char *rootfs) {
    if (rootfs == NULL || *rootfs == '\0') {
        fprintf(stderr, "cbox: invalid rootfs path\n");
        return -1;
    }

    struct stat st;
    if (stat(rootfs, &st) != 0 || !S_ISDIR(st.st_mode)) {
        fprintf(stderr, "cbox: rootfs '%s' is not an accessible directory: %s\n",
                rootfs, strerror(errno != 0 ? errno : ENOTDIR));
        return -1;
    }

    /* Prevent container mount events from propagating back to the host. */
    if (mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL) != 0) {
        fprintf(stderr, "cbox: mount('/', MS_PRIVATE) failed: %s\n", strerror(errno));
        return -1;
    }

    /* Bind-mount rootfs onto itself so pivot_root sees a distinct mount point. */
    if (mount(rootfs, rootfs, NULL, MS_BIND | MS_REC, NULL) != 0) {
        fprintf(stderr, "cbox: bind-mount rootfs '%s' failed: %s\n",
                rootfs, strerror(errno));
        return -1;
    }

    if (chdir(rootfs) != 0) {
        fprintf(stderr, "cbox: chdir('%s') failed: %s\n", rootfs, strerror(errno));
        return -1;
    }

    /* pivot_root(".", ".") swaps old and new root without creating a temp dir. */
    if (pivot_root_syscall(".", ".") != 0) {
        fprintf(stderr, "cbox: pivot_root failed: %s\n", strerror(errno));
        return -1;
    }

    if (umount2(".", MNT_DETACH) != 0) {
        fprintf(stderr, "cbox: umount2 old root failed: %s\n", strerror(errno));
        return -1;
    }

    if (chdir("/") != 0) {
        fprintf(stderr, "cbox: chdir('/') failed: %s\n", strerror(errno));
        return -1;
    }

    if (ensure_dir_mode("/proc", 0555) != 0) {
        return -1;
    }
    if (mount("proc", "/proc", "proc", MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL) != 0) {
        fprintf(stderr, "cbox: mount('/proc') failed: %s\n", strerror(errno));
        return -1;
    }

    if (setup_minimal_dev() != 0) {
        return -1;
    }

    return 0;
}
