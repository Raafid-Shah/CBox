# cbox Architecture & Failure Modes

## 1. End-to-End Syscall Flow

```text
Parent (host)                                 Child (container)
─────────────                                 ─────────────────
mmap(stack + guard page)
pipe2(sync_pipe, O_CLOEXEC)
clone(CLONE_NEWPID|NEWUTS|NEWNS|SIGCHLD) ───▶ close(sync_pipe[1])
close(sync_pipe[0])                           read(sync_pipe[0])  [blocks]
mkdir /sys/fs/cgroup/cbox/cbox_<pid>
write memory.max, memory.swap.max=0,
      pids.max, cpu.max, cgroup.procs
sigaction(SIGINT/SIGTERM)
write(sync_pipe[1], 'R', 1) ─────────────────▶ unblocks on 'R'
close(sync_pipe[1])                           close(sync_pipe[0])
waitpid(child_pid, &status, 0)                sethostname(cfg->hostname)
  │ (forwards SIGINT/SIGTERM via kill)        mount("/", MS_REC|MS_PRIVATE)
  │                                           mount(rootfs, rootfs, MS_BIND|MS_REC)
  │                                           chdir(rootfs)
  │                                           syscall(SYS_pivot_root, ".", ".")
  │                                           umount2(".", MNT_DETACH) -> chdir("/")
  │                                           mount("proc", "/proc", ...)
  │                                           mount("tmpfs", "/dev", ...) + mknod
  │                                           clearenv() -> setenv(PATH, HOME, TERM)
  ◀─────────────────────────────────────────── execvp(cmd) ... exit / killed
check memory.events (oom_kill)
write cgroup.kill=1 -> rmdir(cgroup_path)
munmap(stack + guard page)
```

---

## 2. Key Design Decisions

* **`pivot_root(".", ".")` over `chroot()`:** `chroot()` only alters path resolution for a process and can be escaped by a privileged process via `chdir("..")` / file descriptors outside the jail. `SYS_pivot_root` swaps the root mount of the entire mount namespace and detaches the old root (`umount2(".", MNT_DETACH)`), leaving no host mount reachable. Using `(".", ".")` avoids creating or cleaning up a temporary `.pivot_root` directory inside the rootfs.
* **Explicit 1-Byte Sync Ack (`'R'`) over Close-to-Proceed:** The parent signals readiness by writing `'R'` after cgroup limits and `cgroup.procs` enrollment succeed. If the parent crashes or aborts mid-setup, `read()` returns `0` (EOF) and the child immediately `_exit(1)` instead of running unconstrained.
* **cgroups v2 Swap Disabling (`memory.swap.max = 0`):** Without disabling swap on hosts with swap enabled, memory-hogging containers swap to disk instead of triggering deterministic kernel OOM kills.
* **Guarded Child Stack (`mmap` + `mprotect`):** Allocates a 1 MiB stack with a bottom `PROT_NONE` guard page via `mmap()` and reclaims it via `munmap()` after `waitpid()`.

---

## 3. Documented Failure Modes

1. **OOM Kill Inside Container:**
   When memory usage exceeds `memory.max` (with `memory.swap.max = 0`), the kernel OOM killer sends `SIGKILL` (signal `9`) to the offending container process. The parent captures `WIFSIGNALED(status)` and `WTERMSIG(status) == SIGKILL`, checks `oom_kill > 0` in `<cgroup>/memory.events`, logs the OOM event, exits with `137` (`128 + 9`), and destroys the cgroup.
2. **Parent Crashes Mid-Setup:**
   If the parent dies or closes the write end of `sync_pipe` before writing `'R'`, the child's `read()` returns `0` (EOF) instead of blocking forever or proceeding without resource limits, and the child immediately calls `_exit(1)`.
3. **`pivot_root` Failure:**
   If `rootfs` is missing, not a directory, or cannot be bind-mounted/pivoted, `cbox_fs_setup()` logs `strerror(errno)` and the child calls `_exit(1)`—never falling back to executing on the host filesystem.
4. **Stale Cgroup Directories (`EBUSY`):**
   `rmdir()` on a cgroup v2 directory fails with `EBUSY` if any task or descendant remains attached. `cbox_cgroup_destroy()` writes `"1"` to `cgroup.kill` (Linux >= 5.14, with `SIGKILL` fallback) and retries `rmdir()` briefly so no stale kernel cgroup directories linger.
