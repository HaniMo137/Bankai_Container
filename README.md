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
- A fresh minimal tmpfs rootfs by default, or an optional Alpine rootfs, both
  using `pivot_root` and a private `/dev`.
- A `bankai` launcher that creates the cgroup, spawns the child, attaches its host
  PID, and only then gives it permission to start. Parenting, but with pipes.
- Cgroup v2 parent validation, directory creation, and cleanup after waiting for
  the child, including ordinary startup failures.
- Workload exit-code propagation: `exit 7` means `bankai` returns 7. No creative accounting.

CPU and memory limits are configured before the child is created. Swap is disabled
per container (`memory.swap.max=0`). PID limits, signal forwarding, and cleanup
when the launcher is interrupted are still future work.

## Build and run

You'll need Linux, a C++17 compiler, CMake 3.16+, and a build tool such as Make.
The launcher requires root and a writable cgroup v2 mount at `/sys/fs/cgroup`.
The build automatically downloads a pinned static BusyBox Debian package for
x86_64 or aarch64, verifies its SHA-256 checksum, and extracts it into
`build/dependencies/`. This needs `dpkg-deb`, network access and working TLS
certificates on the first build, but no root or system BusyBox installation.
The verified package is cached in the build directory. Keep the `dependencies/`
folder beside the compiled executable when moving it. No download occurs at runtime.

BusyBox is GPLv2 software, obtained directly from Debian rather than committed
as a binary. The exact version and hashes are in `cmake/ProvisionBusyBox.cmake`.
The extracted copyright notice is retained beside the binary. Corresponding
source is available from https://packages.debian.org/source/trixie/busybox.
If redistributing the binary, comply with its license, including source obligations.
Build and run only from a trusted checkout; Bankai executes the build-local tools
with root privileges.

```sh
cmake -S . -B build
cmake --build build

# Start a BusyBox shell in a fresh isolated tmpfs root filesystem.
sudo ./build/bankai demo 64 25
```

The required arguments are `<name> <memory-MiB> <cpu-percent>`, optionally followed
by a rootfs directory. CPU percentage is 1 to 100 of one logical CPU. Memory
is a positive integer in MiB. The launcher enables the CPU and memory controllers
at `/sys/fs/cgroup` if permitted. Swap is disabled for the new cgroup.

Inside the shell, try `hostname`, `echo $$`, `ps`, and `ls /`, then `exit`.
The minimal filesystem has no host `/home` or `/snap`; it is discarded on exit.
Expect hostname `demo` and shell PID `1`. Names may contain letters, digits, `_`,
and `-`; each launch needs a name whose `bankai_<name>` cgroup doesn't already exist.

For an Alpine filesystem instead (x86_64 or aarch64; download needs `curl` and `tar`):

```sh
sudo bash scripts/download_alpine.sh
cmake -S . -B build -DBANKAI_ALPINE_ROOTFS="$PWD/rootfs/alpine"
cmake --build build
sudo ./build/bankai demo 64 25 "$PWD/rootfs/alpine"
```

Inside, try `cat /etc/os-release`, `hostname`, `echo $$`, and `ps`, then `exit`.
This starts Alpine's `/bin/sh`. Same host kernel, different furniture.

While the container is running, check its host PID from another host terminal:

```sh
cat /sys/fs/cgroup/bankai_demo/cgroup.procs
cat /sys/fs/cgroup/bankai_demo/memory.max  # 67108864
cat /sys/fs/cgroup/bankai_demo/memory.swap.max # 0
cat /sys/fs/cgroup/bankai_demo/cpu.max     # 25000 100000
```

Type `exit 7` inside the container, then run these in the terminal that launched it:

```sh
echo $?  # Expected: 7
test ! -d /sys/fs/cgroup/bankai_demo && echo "Cleanup passed"
```

## Tests

Tests use Bash and Python 3 (standard library only).

```sh
# Name/parent validation and rejected creation; no root needed.
./build/cgroup_lifecycle_test

# Launcher argument checks; no root needed.
ctest --test-dir build -R '^launcher_cli_test$' --output-on-failure

# All registered tests; includes Alpine if configured above.
sudo ctest --test-dir build --output-on-failure

# Exercise creation and cleanup on actual cgroup v2.
sudo ./build/cgroup_lifecycle_test --cgroup-parent /sys/fs/cgroup
sudo ./build/cgroup_resources_test --cgroup-parent /sys/fs/cgroup
```

Lifecycle tests deliberately trigger errors such as "File exists" and "Device or
resource busy". Those are expected: the tests check that failure paths behave.
Look for `All cgroup validation tests passed` in the default mode, or
`All lifecycle tests passed` when testing real cgroups, before declaring victory.

GitHub Actions runs namespace, Alpine rootfs, cgroup validation, and real cgroup
lifecycle tests. Launcher integration tests check namespace/cgroup membership,
resource limit readback, exit codes, signal termination, cleanup, and startup failures, with the minimal rootfs and
Alpine when configured. `namespace_test` remains the separate namespace test harness.

This is an educational, privileged runtime. Use trusted rootfs images and commands,
preferably in a VM. The downloaded rootfs is writable and shared between launches;
network/user namespaces, capability restrictions, and seccomp are still absent.
Root filesystem isolation is not a security boundary against privileged workloads.

## The team

Mohammed- Rida El hani & Yahya Mansoub

Two developers, one kernel, plenty of ways to get `Permission denied`.
