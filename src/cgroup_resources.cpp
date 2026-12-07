#include "cgroup_manager.hpp"

#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>

namespace {

// Cgroup control files expect one complete command per write.
bool writeControlFile(const std::string& path, const std::string& value) {
    const int fd = open(path.c_str(), O_WRONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd == -1) {
        std::perror(path.c_str());
        return false;
    }

    ssize_t written;
    do {
        written = write(fd, value.data(), value.size());
    } while (written == -1 && errno == EINTR);

    const bool success = written >= 0 &&
                         static_cast<std::size_t>(written) == value.size();
    if (written == -1)
        std::perror(path.c_str());
    else if (!success)
        std::fprintf(stderr, "Incomplete write to %s\n", path.c_str());

    if (close(fd) == -1) {
        std::perror("close cgroup control file");
        return false;
    }
    return success;
}

} // namespace

bool enableResourceControllers(const std::string& parent) {
    if (!validateCgroupParent(parent))
        return false;
    return writeControlFile(parent + "/cgroup.subtree_control", "+cpu +memory\n");
}

bool setMemoryLimit(const Cgroup& group, int memoryMB) {
    if (!group.created() || memoryMB <= 0) {
        std::fprintf(stderr, "Invalid cgroup or memory limit\n");
        return false;
    }

    // Convert MiB to bytes using 64-bit arithmetic.
    const long long bytes = static_cast<long long>(memoryMB) * 1024 * 1024;
    // Do not allow swap to bypass the configured RAM budget.
    return writeControlFile(group.path() + "/memory.max", std::to_string(bytes) + "\n") &&
           writeControlFile(group.path() + "/memory.swap.max", "0\n");
}

bool setCpuLimit(const Cgroup& group, int cpuPercent) {
    if (!group.created() || cpuPercent <= 0 || cpuPercent > 100) {
        std::fprintf(stderr, "Invalid cgroup or CPU percentage (1-100)\n");
        return false;
    }

    // CPU quota is measured in microseconds per 100 ms period.
    constexpr int period = 100000;
    const int quota = cpuPercent * period / 100;
    return writeControlFile(group.path() + "/cpu.max",
                            std::to_string(quota) + " " + std::to_string(period) + "\n");
}
