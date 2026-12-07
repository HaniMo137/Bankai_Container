# Bankai

A small Linux container runtime built from scratch in C++17. We're learning what
happens underneath containers, one syscall and suspicious error message at a time.

## The idea

- **Namespaces decide what a process sees.** PID isolation gives it its own process
  IDs, UTS isolation gives it its own hostname, and mount isolation gives it a
  separate mount view. Main-character energy: the shell thinks it's PID 1.
- **Cgroups decide what a process can consume.** CPU, memory, swap, and process-count
  limits keep that main character from eating the entire machine.

## What works today

- PID, UTS, and mount namespaces, with a fresh `/proc`.
- An optional Alpine rootfs using `pivot_root`, plus a private `/dev`.
- A parent-child synchronization pipe, ready for cgroup attachment.
- Cgroup v2 directory creation and cleanup, with lifecycle tests.

PID attachment, resource limits, and the final CLI are still coming. The current
launcher is `namespace_test`; it does **not** apply cgroup limits yet. The cgroup
department has an office, but hasn't hired any processes.

## Build and run

You'll need Linux, a C++17 compiler, CMake 3.16+, and a build tool such as Make.
Namespace tests require root; real cgroup tests also need a writable cgroup v2 mount.

```sh
cmake -S . -B build
cmake --build build

# Start Bash with namespace isolation, using the host filesystem.
sudo ./build/namespace_test
```

Inside the shell, try `hostname`, `echo $$`, and `ps`, then `exit`.
Expect hostname `bankai-test` and shell PID `1`.

For an Alpine filesystem instead (x86_64 or aarch64; download needs `curl` and `tar`):

```sh
sudo bash scripts/download_alpine.sh
cmake -S . -B build -DBANKAI_ALPINE_ROOTFS="$PWD/rootfs/alpine"
cmake --build build
sudo ./build/namespace_test "$PWD/rootfs/alpine"
```

Inside, try `cat /etc/os-release`, `hostname`, `echo $$`, and `ps`, then `exit`.
This starts Alpine's `/bin/sh`. Same host kernel, different furniture.

## Tests

```sh
# Name/parent validation and rejected creation; no root needed.
./build/cgroup_lifecycle_test

# All registered tests; includes Alpine if configured above.
sudo ctest --test-dir build --output-on-failure

# Exercise creation and cleanup on actual cgroup v2.
sudo ./build/cgroup_lifecycle_test --cgroup-parent /sys/fs/cgroup
```

Lifecycle tests deliberately trigger errors such as "File exists" and "Device or
resource busy". Those are expected: the tests check that failure paths behave.
Look for `All cgroup validation tests passed` in the default mode, or
`All lifecycle tests passed` when testing real cgroups, before declaring victory.

GitHub Actions runs namespace, Alpine rootfs, cgroup validation, and real cgroup
lifecycle tests.

This is an educational, privileged runtime. Use trusted rootfs images and commands,
preferably in a VM. The downloaded rootfs is writable and shared between launches;
network/user namespaces, capability restrictions, and seccomp are still absent.

## The team

Mohammed- Rida El hani & Yahya Mansoub

Two developers, one kernel, plenty of ways to get `Permission denied`.
