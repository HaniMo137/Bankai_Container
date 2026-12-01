# Bankai
 A lightweight container using Linux namespaces and control groups (cgroups) 

## Optional Alpine root filesystem

Download and extract the official Alpine 3.24.4 minirootfs (x86_64 or aarch64):

```sh
sudo bash scripts/download_alpine.sh
cmake -S . -B build -DBANKAI_ALPINE_ROOTFS="$PWD/rootfs/alpine"
cmake --build build
sudo ctest --test-dir build --output-on-failure
```

Launch the namespace test harness with Alpine:

```sh
sudo ./build/namespace_test "$PWD/rootfs/alpine"
cat /etc/os-release
hostname
echo $$
ps
exit
```

Calling the harness without a rootfs still starts the original host Bash.
The final `bankai` launcher can optionally set `ContainerArgs::rootfs` before
calling `createContainer()`. Existing three-field initializers still work.
The child waits for the parent to attach it to the cgroup, then sets its
hostname, makes mount propagation private, bind mounts the selected rootfs,
switches root using `pivot_root`, detaches the old root, sets up `/dev` and
`/proc`, and starts `/bin/sh`. No changes to the cgroup interface are required.

This is an educational, privileged runtime, not a security sandbox. Use only
trusted rootfs directories and commands, preferably in a VM. The downloaded
rootfs is writable and shared across launches; there are no private image
layers, network or user namespaces, dropped capabilities, or seccomp policies.
The namespace test harness does not apply cgroup limits. A rootfs is user space,
not a separate OS kernel. The download is checked against the official SHA-256
file, not independently signature-verified. The downloaded filesystem is ignored
by Git and should not be committed.
