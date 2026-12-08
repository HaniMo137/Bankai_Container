#include "cgroup_manager.hpp"
#include "namespaces.hpp"

#include <cerrno>
#include <charconv>
#include <csignal>
#include <cstdio>
#include <string>
#include <sys/wait.h>
#include <unistd.h>

// Parse a positive decimal integer without accepting trailing characters.
static bool parsePositiveInt(const std::string& text, int& value) {
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size() && value > 0;
}

int main(int argc, char** argv) {
    if (argc == 2 && std::string(argv[1]) == "--version") {
        std::printf("Bankai %s\n", BANKAI_VERSION);
        return 0;
    }

    // First tell us who we're spawning before we start bothering the kernel :D
    // argv[0] is the program (bankai), argv[1] is the name, and argv[2] is optional (but recommended!)
    // Updated arguments: argv[2] is memory, argv[3] is CPU, argv[4] is optional rootfs. Without it, use a minimal isolated rootfs.
    if (argc != 4 && argc != 5) {
        std::fprintf(stderr, "Usage: %s <name> <memory-MiB> <cpu-percent> [rootfs-directory]\n", argv[0]);
        return 1;
    }
    const std::string name = argv[1];
    const std::string rootfsPath = argc == 5 ? argv[4] : "";
    if (!isValidCgroupName(name)) {
        std::fprintf(stderr, "Invalid container name: %s\n", name.c_str());
        return 1;
    }

    int memoryMB = 0;
    int cpuPercent = 0;
    if (!parsePositiveInt(argv[2], memoryMB)) {
        std::fprintf(stderr, "Invalid memory limit (positive MiB required)\n");
        return 1;
    }
    if (!parsePositiveInt(argv[3], cpuPercent) || cpuPercent > 100) {
        std::fprintf(stderr, "Invalid CPU percentage (1-100)\n");
        return 1;
    }

    // Get the child a cgroup address.
    // We can move it in, but CPU/memory/PID rent limits aren't implemented yet.
    // Basically an apartment with no budget rules. For now :P
    // Update: CPU and memory limits are now configured before cloning.
    const std::string cgroupParent = "/sys/fs/cgroup";
    if (!enableResourceControllers(cgroupParent))
        return 1;

    Cgroup group;
    if (!createCgroup(group, cgroupParent, name))
        return 1;
    if (!setMemoryLimit(group, memoryMB) || !setCpuLimit(group, cpuPercent)) {
        cleanupCgroup(group);
        return 1;
    }

    // The "wait for your parent" pipe. One byte means go, nothing means wait.
    // fd[0] reads, fd[1] writes. The child will block before running its shell. (Thanks to namespaces work)
    // If this fails, no baby exists yet; just clean up its mess.
    int fd[2];
    if (pipe(fd) == -1) {
        std::perror("pipe");
        if (!cleanupCgroup(group))
            return 1;
        return 1;
    }
    ContainerArgs args{name, fd[0], fd[1], rootfsPath};

    // Create our beloved process. We get its HOST PID, which cgroups need.
    // Inside its PID namespace it calls itself PID 1.
    // containerMain() closes its writer and waits on the pipe before setup/exec.
    const pid_t pid = createContainer(args);
    if (pid == -1) {
        // clone said nope. No child to wait for, but we still own both pipe ends.
        // Try closing BOTH and reporting thee errors , then remove the empty cgroup.
        if (close(fd[0]) == -1)
            std::perror("close pipe read end");
        if (close(fd[1]) == -1)
            std::perror("close pipe write end");
        if (!cleanupCgroup(group))
            return 1;
        return 1;
    }

    // Parent gives permission, child listens. Thus, we close the parent's read end.
    // Keep our own mistakes in launcherError; don't blame them on the child :P
    // If setup fails, no release byte.
    bool launcherError = false;
    if (close(fd[0]) == -1) {
        std::perror("close pipe read end");
        launcherError = true;
    }
    const bool attached = !launcherError && attachPid(group, pid);

    // Attached? Now we can send the tiny the byte.
    // Ignore SIGPIPE AFTER clone so only the parent gets this change.
    // If the child already left, write reports EPIPE instead of taking us out too lol.
    bool released = false;
    if (attached) {
        if (std::signal(SIGPIPE, SIG_IGN) == SIG_ERR) {
            std::perror("ignore SIGPIPE");
        } else {
            ssize_t written;
            do {
                written = write(fd[1], "1", 1);
            } while (written == -1 && errno == EINTR);

            if (written == 1) {
                // The child prepares its rootfs, then waits for its UID/GID maps.
                released = mapContainerUser(args, pid);
            } else if (written == -1) {
                std::perror("write child release byte");
            } else {
                // Zero bytes? Bruh, we asked for ONE. The child still has no go-ahead.
                // No -1 means errno isn't our witness here; don't use perror. (google the diff)
                std::fprintf(stderr, "Incomplete child release write\n");
            }
        }
    }

    closeUserSync(args);

    // Close the writer whether setup worked or absolutely faceplanted.
    // No byte + all writers closed = EOF. The waiting child exits without exec.
    // Otherwise we'd leave it waiting for permission until the end of time.
    if (close(fd[1]) == -1) {
        std::perror("close pipe write end");
        launcherError = true;
    }

    // Parenting duties: wait and reap, even if we cancelled the launch.
    // EINTR means "a signal interrupted you", not "the child is done". Try again.
    // status tells the real story after waitpid succeeds. No fortune-telling :>
    int status = 0;
    pid_t waited;
    do {
        waited = waitpid(pid, &status, 0);
    } while (waited == -1 && errno == EINTR);
    if (waited == -1) {
        std::perror("waitpid");
        launcherError = true;
    }

    // Child dealt with, time to clean the mess.
    if (!cleanupCgroup(group))
        launcherError = true;

    // If WE messed up, return 1.
    // Otherwise pass its exit code through: exit 7 stays 7, not a random 0.
    // Killed by a signal? Shell convention: 128 + signal. SIGKILL (9) gives 137 (Ball knowledge *-*).
    if (launcherError || !attached || !released)
        return 1;
    if (WIFEXITED(status))
        return WEXITSTATUS(status);
    if (WIFSIGNALED(status))
        return 128 + WTERMSIG(status);
    return 1;
}
