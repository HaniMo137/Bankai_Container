<h1 align="center">
  <img src="assets/kon.png" alt="Kon pixel-art mascot" width="128"><br>
  Bankai <sup>v0.1.0</sup>
</h1>

A small Linux container runtime built from scratch in C++17. We're learning what
happens underneath containers, one syscall and suspicious error message at a time.

## The idea

- **Namespaces decide what a process sees.** PID isolation gives it its own process
  IDs, UTS isolation gives it its own hostname, and mount isolation gives it a
  separate mount view. Main-character energy: the shell thinks it's PID 1.
- **Cgroups decide what a process can consume.** CPU, memory, swap, and process-count
  limits keep that main character from eating the entire machine.

## What works today

- PID, UTS, mount, network, and user namespaces, with a fresh `/proc`.
- Loopback-only networking: no host interfaces, external routes, veth or NAT.
- Container UID/GID 0 maps to unprivileged host UID/GID 65534; host supplementary
  groups are cleared and `no_new_privs` is set before starting the shell.
- A fresh minimal tmpfs rootfs by default, or an optional Alpine rootfs, both
  using `pivot_root` and a private `/dev`.
- A `bankai` launcher that creates the cgroup, spawns the child, attaches its host
  PID, and only then gives it permission to start. Parenting, but with pipes.
  After privileged rootfs setup, a second handshake maps the child into its
  user namespace before it executes the shell.
- Cgroup v2 parent validation, directory creation, and cleanup after waiting for
  the child, including ordinary startup failures.
- Workload exit-code propagation: `exit 7` means `bankai` returns 7. No creative accounting.

CPU and memory limits are configured before the child is created. Swap is disabled
per container (`memory.swap.max=0`). PID limits, signal forwarding, and cleanup
when the launcher is interrupted are still future work.

## Build and run

You'll need Linux, a C++17 compiler, CMake 3.16+, and a build tool such as Make.
The launcher requires root, kernel support for user and network namespaces,
and a writable cgroup v2 mount at `/sys/fs/cgroup`.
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
Build and run only from a trusted checkout; Bankai uses the build-local binary
and performs privileged filesystem setup before dropping host-root identity.

```sh
cmake -S . -B build
cmake --build build

# Start a BusyBox shell in a fresh isolated tmpfs root filesystem.
sudo ./build/bankai demo 64 25
```

Check the compiled version without root: `./build/bankai --version`.
The version follows semantic versioning and is defined in `CMakeLists.txt`.


The required arguments are `<name> <memory-MiB> <cpu-percent>`, optionally followed
by a rootfs directory. CPU percentage is 1 to 100 of one logical CPU. Memory
is a positive integer in MiB. The launcher enables the CPU and memory controllers
at `/sys/fs/cgroup` if permitted. Swap is disabled for the new cgroup.

Inside the shell, try `hostname`, `echo $$`, `ps`, and `ls /`, then `exit`.
The minimal filesystem has no host `/home` or `/snap`; it is discarded on exit.
Expect hostname `demo` and shell PID `1`. Run `id -u`, `id -g`, `ip addr`,
and `ip route` to inspect identity and networking. UID/GID are 0 inside, and
only loopback (`lo`) is available; there is no external network access. Names may contain letters, digits, `_`,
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
pid=$(cat /sys/fs/cgroup/bankai_demo/cgroup.procs)  # idle shell only
sudo cat /proc/$pid/uid_map /proc/$pid/gid_map  # 0 65534 1 (each)
sudo grep -E "^(Uid|Gid|Groups|NoNewPrivs):" /proc/$pid/status
sudo readlink /proc/$pid/ns/user /proc/$pid/ns/net
readlink /proc/self/ns/user /proc/self/ns/net
```

Type `exit 7` inside the container, then run these in the terminal that launched it:

```sh
echo $?  # Expected: 7
test ! -d /sys/fs/cgroup/bankai_demo && echo "Cleanup passed"
```

## Install as a host command

From a trusted checkout, run this as your normal user:

```sh
bash scripts/install_bankai.sh
bankai --version
sudo bankai demo 64 25
# Optional external rootfs:
sudo bankai demo 64 25 "$PWD/rootfs/alpine"
```

The script configures a Release build, compiles it (including the verified
BusyBox download), runs the three unprivileged tests, and installs using sudo
when needed. Install prerequisites yourself: a C++17 compiler (`c++`), CMake,
Make, `dpkg-deb`, Python 3, Bash, standard Linux coreutils, and TLS certificates.
It stops on any build, test, or installation failure.

The executable lives at `/usr/local/libexec/bankai/bankai`, with BusyBox and its
copyright notice in the adjacent `dependencies/` directory. A symlink at
`/usr/local/bin/bankai` exposes the command. The installed files are independent
of the checkout and build directory. Re-running the script updates the installation;
stop running containers first. An unrelated existing `bin/bankai` is rejected.
Ensure `/usr/local/bin` is in your PATH. Root is still required to launch containers.

```sh
# Full validation on a host with root, working namespaces and writable cgroup v2:
bash scripts/install_bankai.sh --integration

# Custom build directory, prefix, or parallelism:
bash scripts/install_bankai.sh --build-dir /tmp/bankai-build --jobs 4 --prefix /opt/bankai
```

`--integration` runs all configured CTest tests and both real cgroup test modes
before installation. Alpine tests are included if the build directory was already
configured with `BANKAI_ALPINE_ROOTFS`; the installer uses the minimal rootfs by
default and does not download Alpine. A custom prefix needs its `bin` directory
in PATH (or invoke the command by its full path, including with sudo).

To uninstall the default installation:

```sh
sudo rm -- /usr/local/bin/bankai
sudo rm -- /usr/local/libexec/bankai/bankai /usr/local/libexec/bankai/dependencies/busybox /usr/local/libexec/bankai/dependencies/copyright
sudo rmdir -- /usr/local/libexec/bankai/dependencies /usr/local/libexec/bankai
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
preferably in a VM. The launcher performs privileged setup before entering the
user namespace, so the shell cannot administer namespaces owned by the host user
namespace. The launcher maps all containers to the same host UID/GID 65534; there
is no per-container subordinate ID allocation. Only a single UID/GID is mapped.
Host-root-owned files in Alpine are not writable by mapped root; HOME is /tmp.
The optional rootfs is still a shared directory, not a copy-on-write image.
IPC isolation, explicit capability filtering, seccomp, and production security
policies are still absent. This is not a hardened sandbox for untrusted code.

## The team

Mohammed- Rida El hani & Yahya Mansoub

Two developers, one kernel, plenty of ways to get `Permission denied`.
