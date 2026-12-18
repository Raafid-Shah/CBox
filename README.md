# cbox

A minimal Linux container runtime written from scratch in C11 (~500 lines) using raw Linux kernel primitives: `clone()` namespaces (`CLONE_NEWPID`, `CLONE_NEWUTS`, `CLONE_NEWNS`), `pivot_root()`, `/proc` + minimal `/dev` mounts, cgroups v2 (`memory.max`, `pids.max`, `cpu.max`), and `sigaction()` signal forwarding.

> **Platform note:** `cbox` targets Linux (tested/built for Ubuntu Linux with cgroups v2 unified hierarchy).

## Repository Layout

```text
cbox/
├── .github/workflows/ci.yml  # Strict build, cppcheck, Valgrind unit tests, integration tests
├── include/                  # Public headers (cbox.h, cgroup.h, fs.h)
├── src/                      # C11 runtime (main, container, cgroup, fs, signals)
├── scripts/fetch_rootfs.sh   # Downloads & verifies Alpine minirootfs (~3 MB)
├── tests/                    # Unit tests, OOM helper, isolation suite, latency benchmark
├── Makefile                  # Build, lint, test, valgrind, asan, bench targets
└── ARCHITECTURE.md           # Syscall flow, design decisions, and failure modes
```

## Quick Start (Ubuntu Linux)

```bash
# 1. Build with strict C11 warnings
make build

# 2. Fetch a minimal Alpine Linux rootfs into ./rootfs
./scripts/fetch_rootfs.sh

# 3. Launch an isolated shell
sudo ./cbox run --rootfs ./rootfs --hostname cbox --memory 64M --pids 32 --cpu 50 /bin/sh
```

Inside the container:
```sh
hostname   # cbox
echo $$    # 1
ps         # only container processes
```

## CLI Reference

```text
cbox run [OPTIONS] [--] <command> [args...]
  --rootfs <path>     Container root filesystem (default: ./rootfs)
  --hostname <name>   Container hostname (default: cbox)
  --memory <limit>    Memory limit, e.g. 64M, 1G (default: 64M)
  --pids <count>      Max processes/threads (default: 32)
  --cpu <percent>     CPU quota % of one core, 1-1000 (default: 50)
```

## Testing & Verification

```bash
# Non-privileged unit tests + Valgrind leak check
make test
make valgrind

# Static analysis
make lint

# Full namespace, pivot_root, OOM (exit 137), and cgroup teardown tests (requires root)
sudo make test-integration
```

## Profiling & Benchmarks

Run these on your Linux host after `make build` and `./scripts/fetch_rootfs.sh`:

```bash
# 1. Syscall audit (parent + child)
sudo strace -f -c ./cbox run --rootfs ./rootfs /bin/true

# 2. Cold-start latency (100 sequential runs via CLOCK_MONOTONIC)
sudo make bench

# 3. ASan/UBSan runtime check
make asan && sudo ./cbox run --rootfs ./rootfs /bin/true
```

Record your measured outputs below after running on Ubuntu:
* **Valgrind (`make valgrind`):** _pending Linux run_
* **`strace -f -c` syscall count:** _pending Linux run_
* **`cbox` cold-start p50 / p99 vs. `docker run --rm alpine /bin/true`:** _pending Linux run_
