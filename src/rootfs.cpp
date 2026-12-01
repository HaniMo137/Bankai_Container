#include "rootfs.hpp"
#include <cstdio>
#include <filesystem>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <unistd.h>

namespace {

[[noreturn]] void fail(const char* operation) {
    std::perror(operation);
    _exit(1);
}

bool realDirectory(const std::filesystem::path& path) {
    struct stat info {};
    return lstat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
}

void createDevice(const char* path, unsigned int major, unsigned int minor) {
    if (mknod(path, S_IFCHR | 0666, makedev(major, minor)) == -1)
        fail(path);
    if (chmod(path, 0666) == -1)
        fail(path);
}

} // namespace

void switchRootfs(const std::string& rootfs) {
    std::error_code ec;
    const auto root = std::filesystem::canonical(rootfs, ec);
    if (ec || root == "/" || !realDirectory(root) ||
        !realDirectory(root / "proc") || !realDirectory(root / "dev")) {
        std::fprintf(stderr, "Invalid rootfs: %s (requires real proc and dev directories)\n",
                     rootfs.c_str());
        _exit(1);
    }

    // pivot_root needs the new root to be a mount point.
    if (mount(root.c_str(), root.c_str(), nullptr, MS_BIND, nullptr) == -1)
        fail("bind mount rootfs");
    if (chdir(root.c_str()) == -1)
        fail("chdir rootfs");

    // Stack the old root above the new root and detach it.
    if (syscall(SYS_pivot_root, ".", ".") == -1)
        fail("pivot_root");
    if (umount2(".", MNT_DETACH) == -1)
        fail("detach old root");
    if (chdir("/") == -1)
        fail("chdir /");

    // A small private /dev, rather than exposing the host's devices.
    if (mount("tmpfs", "/dev", "tmpfs", MS_NOSUID | MS_NOEXEC,
              "mode=0755,size=1m") == -1)
        fail("mount /dev");
    createDevice("/dev/null", 1, 3);
    createDevice("/dev/zero", 1, 5);
    createDevice("/dev/random", 1, 8);
    createDevice("/dev/urandom", 1, 9);
    createDevice("/dev/tty", 5, 0);
}
