#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "namespaces.hpp"
#include "namespace_identity.hpp"
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <grp.h>
#include <net/if.h>
#include <sched.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <unistd.h>

namespace {
constexpr unsigned int HOST_ID = 65534;

[[noreturn]] void fail(const char* message) {
    perror(message);
    _exit(1);
}

bool sendByte(int fd, char value) {
    ssize_t n;
    do { n = send(fd, &value, 1, MSG_NOSIGNAL); } while (n == -1 && errno == EINTR);
    return n == 1;
}

bool receiveByte(int fd, char expected) {
    char value = 0;
    ssize_t n;
    do { n = read(fd, &value, 1); } while (n == -1 && errno == EINTR);
    return n == 1 && value == expected;
}

bool writeMap(const std::string& path, const std::string& value) {
    const int fd = open(path.c_str(), O_WRONLY | O_CLOEXEC);
    if (fd == -1) {
        perror(path.c_str());
        return false;
    }
    ssize_t n;
    do { n = write(fd, value.data(), value.size()); } while (n == -1 && errno == EINTR);
    const bool ok = n == static_cast<ssize_t>(value.size());
    if (n == -1)
        perror(path.c_str());
    else if (!ok)
        std::fprintf(stderr, "Incomplete write: %s\n", path.c_str());
    const bool closed = close(fd) == 0;
    if (!closed)
        perror("close identity map");
    return ok && closed;
}
} // namespace

void configureLoopback() {
    // A new network namespace starts with only a down loopback interface.
    const int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (fd == -1)
        fail("loopback socket");
    struct ifreq req {};
    std::strncpy(req.ifr_name, "lo", IFNAMSIZ - 1);
    if (ioctl(fd, SIOCGIFFLAGS, &req) == -1)
        fail("read loopback flags");
    req.ifr_flags |= IFF_UP;
    if (ioctl(fd, SIOCSIFFLAGS, &req) == -1)
        fail("enable loopback");
    if (close(fd) == -1)
        fail("close loopback socket");
}

void enterUserNamespace(int syncFd) {
    // Mount/device setup is complete; discard host groups before changing identity.
    if (setgroups(0, nullptr) == -1)
        fail("clear supplementary groups");
    if (unshare(CLONE_NEWUSER) == -1)
        fail("unshare user namespace");
    if (!sendByte(syncFd, 'R') || !receiveByte(syncFd, 'M')) {
        std::fprintf(stderr, "User namespace mapping cancelled\n");
        _exit(1);
    }
    if (close(syncFd) == -1)
        fail("close user namespace socket");

    // The new namespace maps root to a non-root host identity.
    if (setresgid(0, 0, 0) == -1 || setresuid(0, 0, 0) == -1)
        fail("switch to mapped container root");
    if (getuid() != 0 || geteuid() != 0 || getgid() != 0 || getegid() != 0) {
        std::fprintf(stderr, "Unexpected container identity\n");
        _exit(1);
    }
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) == -1)
        fail("no_new_privs");
}

bool mapContainerUser(ContainerArgs& args, pid_t pid) {
    const int fd = args.userSync[0];
    if (!receiveByte(fd, 'R')) {
        std::fprintf(stderr, "Child did not reach user namespace setup\n");
        return false;
    }
    const std::string proc = "/proc/" + std::to_string(pid) + "/";
    const std::string map = "0 " + std::to_string(HOST_ID) + " 1\n";
    if (!writeMap(proc + "uid_map", map) ||
        !writeMap(proc + "setgroups", "deny\n") ||
        !writeMap(proc + "gid_map", map))
        return false;
    if (!sendByte(fd, 'M')) {
        std::fprintf(stderr, "Cannot release mapped child\n");
        return false;
    }
    return true;
}

void closeUserSync(ContainerArgs& args) {
    if (args.userSync[0] != -1) {
        if (close(args.userSync[0]) == -1)
            perror("close parent user namespace socket");
        args.userSync[0] = -1;
    }
}
