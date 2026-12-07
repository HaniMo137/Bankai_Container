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

void createMinimalRootfs() {
    // The mount namespace is already private; this tmpfs never changes host /tmp.
    const std::filesystem::path root = "/tmp";
    if (!realDirectory(root)) {
        std::fprintf(stderr, "Default rootfs requires a real /tmp directory\n");
        _exit(1);
    }
    if (mount("tmpfs", root.c_str(), "tmpfs", MS_NOSUID | MS_NODEV,
              "mode=0755,size=16m") == -1)
        fail("mount minimal rootfs");

    std::error_code ec;
    for (const char* dir : {"bin", "proc", "dev", "tmp", "root"}) {
        std::filesystem::create_directory(root / dir, ec);
        if (ec) {
            std::fprintf(stderr, "Create minimal rootfs: %s\n", ec.message().c_str());
            _exit(1);
        }
    }
    // Static BusyBox supplies the shell and basic tools without host libraries.
    std::filesystem::copy_file("/usr/bin/busybox", root / "bin/busybox", ec);
    if (ec) {
        std::fprintf(stderr, "Copy BusyBox: %s (install busybox-static)\n",
                     ec.message().c_str());
        _exit(1);
    }
    if (chmod((root / "bin/busybox").c_str(), 0755) == -1 ||
        chmod((root / "tmp").c_str(), 01777) == -1)
        fail("chmod minimal rootfs");
    for (const char* applet : {"sh", "hostname", "ps", "ls", "cat", "grep", "yes",
                               "awk", "sleep", "head", "wc", "dd", "mkdir", "touch", "rm"}) {
        std::filesystem::create_symlink("busybox", root / "bin" / applet, ec);
        if (ec) {
            std::fprintf(stderr, "Create BusyBox applet: %s\n", ec.message().c_str());
            _exit(1);
        }
    }
    switchRootfs(root.string());
}
