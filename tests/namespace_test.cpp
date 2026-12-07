#include "namespaces.hpp"
#include <unistd.h>
#include <sys/wait.h>
#include <cstdio>
#include <csignal>

int main(int argc, char** argv) {
    if (argc > 2) {
        std::fprintf(stderr, "Usage: %s [rootfs-directory]\n", argv[0]);
        return 1;
    }
    int fd[2];

    if (pipe(fd) == -1) {
        perror("pipe");
        return 1;
    }

    ContainerArgs args{"bankai-test", fd[0], fd[1]};

    if (argc == 2)
        args.rootfs = argv[1];

    pid_t pid = createContainer(args);

    if (pid == -1) {
        close(fd[0]);
        close(fd[1]);
        return 1;
    }

    close(fd[0]);

    if (std::signal(SIGPIPE, SIG_IGN) == SIG_ERR ||
        write(fd[1], "1", 1) != 1 || !mapContainerUser(args, pid)) {
        closeUserSync(args);
        close(fd[1]);
        waitpid(pid, nullptr, 0);
        return 1;
    }

    closeUserSync(args);
    close(fd[1]);

    int status;

    if (waitpid(pid, &status, 0) == -1)
        return 1;

    return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}
