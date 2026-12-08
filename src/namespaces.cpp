
// don't know what them flags mean 
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
// yah yah gotcha basically this is the implementation of the namespaces.hpp file, 
// which is the interface for the containerization stuff.


#include "namespaces.hpp"
#include "rootfs.hpp"
#include "namespace_identity.hpp"
#include <cstdio>
#include <unistd.h>
#include <sys/mount.h>
#include <sched.h>
#include <signal.h>
#include <sys/socket.h>
#include <cerrno>


constexpr int STACK_SIZE = 1024 * 1024;
alignas(16) static char childStack[STACK_SIZE];

// cloning the child process here. 

pid_t createContainer(ContainerArgs& args) {
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, args.userSync) == -1) {
        perror("user namespace socketpair");
        return -1;
    }

    int flags = CLONE_NEWPID
              | CLONE_NEWUTS
              | CLONE_NEWNS
              | CLONE_NEWNET
              | SIGCHLD;

    pid_t pid = clone(
        containerMain,
        childStack + STACK_SIZE,
        flags,
        &args
    );

    if (pid == -1) {
        perror("clone");
        closeUserSync(args);
    }
    close(args.userSync[1]);
    args.userSync[1] = -1;

    return pid;
}


int containerMain(void* arg) {
    auto* args = static_cast<ContainerArgs*>(arg);

    close(args->pipeWrite);
    close(args->userSync[0]);

    char signal;

    ssize_t received;
    do {
        received = read(args->pipeRead, &signal, 1);
    } while (received == -1 && errno == EINTR);
    if (received != 1 || signal != '1') {
        close(args->pipeRead);
        return 1;
    }

    close(args->pipeRead);

    configureHostname(args->hostname);
    configureMounts(args->rootfs);
    configureLoopback();
    enterUserNamespace(args->userSync[1]);
    executeShell("/bin/sh");

    return 1;
}

// Change the hostname inside the new UTS namespace.
void configureHostname(const std::string& name) {
    if (sethostname(name.c_str(), name.size()) == -1) {
        perror("sethostname");
        _exit(1);
    }
}


void configureMounts(const std::string& rootfs) {
    // We be using MS_PRIVATE to prevent changes from propagating to the host system, and MS_REC to apply it recursively to all mounts.
    if (mount(nullptr, "/", nullptr, MS_REC | MS_PRIVATE, nullptr) == -1) {
        perror("mount propagation");
        _exit(1);
    }
    if (rootfs.empty())
        createMinimalRootfs();
    else
        switchRootfs(rootfs);

    // be mounting the proc filesystem to /proc in the new namespace.
    // This is necessary for many system utilities to function correctly, 
    // as they rely on /proc to access process and system information.
    if (mount("proc", "/proc", "proc", MS_NOSUID | MS_NODEV | MS_NOEXEC, nullptr) == -1) {
        perror("mount proc");
        _exit(1);
    }
}

// create the happy baby shell that we will be commanding through. 
void executeShell(const char* shell) {
    char* args[] = {
        const_cast<char*>(shell),
        nullptr
    };
    // env variables available inside the bash shell, we can add more if we want to.
    char* env[] = {
        const_cast<char*>("PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin"),
        const_cast<char*>("TERM=xterm"),
        const_cast<char*>("HOME=/tmp"),
        nullptr
    };

    execve(shell, args, env);

    perror("execve");
    _exit(1);
}
