#include "cgroup_manager.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <linux/magic.h>
#include <stdexcept>
#include <string>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <unistd.h>

namespace {

void require(bool condition, const char* message) {
    if (!condition)
        throw std::runtime_error(message);
}

// Own only our unique test directory and its known children. Never recurse
// through cgroupfs: its interface files belong to the kernel.
struct Workspace {
    std::string path;

    explicit Workspace(const std::string& parent) {
        std::string pattern = parent + "/bankai_test_XXXXXX";
        if (!mkdtemp(pattern.data())) {
            std::perror("mkdtemp test workspace");
            throw std::runtime_error("Cannot create test workspace");
        }
        path = pattern;
    }

    ~Workspace() {
        // Best-effort fallback if a test throws before explicit cleanup.
        rmdir((path + "/bankai_group/child").c_str());
        rmdir((path + "/bankai_group").c_str());
        rmdir((path + "/bankai_other").c_str());
        rmdir(path.c_str());
    }

    Workspace(const Workspace&) = delete;
    Workspace& operator=(const Workspace&) = delete;
};

void testNameValidation() {
    const std::string valid[] = {
        "demo", "my-container_2",
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-"
    };
    for (const auto& name : valid)
        require(isValidCgroupName(name), "Valid name was rejected");

    const std::string invalid[] = {
        "", ".", "..", "../escape", "hello/world", "hello world",
        "/sys/fs/cgroup/demo", "demo\n", "demo\t", "demo!",
        std::string("demo\0bad", 8)
    };
    for (const auto& name : invalid)
        require(!isValidCgroupName(name), "Invalid name was accepted");
}

void testLifecycle(const std::string& parent, bool realCgroup) {
    Workspace workspace(parent);
    Cgroup group;
    const std::string expectedPath = workspace.path + "/bankai_group";

    // Creation must apply validation before changing state or calling mkdir.
    const std::string invalid[] = {
        "", ".", "..", "../escape", "hello/world", "hello world",
        "/sys/fs/cgroup/demo", "demo\n", std::string("demo\0bad", 8)
    };
    for (const auto& name : invalid) {
        Cgroup rejected{"unchanged"};
        require(!createCgroup(rejected, workspace.path, name),
                "Creation accepted an invalid name");
        require(!rejected.created, "Invalid name recorded ownership");
        require(rejected.path == "unchanged", "Invalid name changed the path");
        require(cleanupCgroup(rejected), "Cleanup after invalid name must succeed");
    }

    require(cleanupCgroup(group), "Initial cleanup must be a successful no-op");
    require(!group.created && group.path.empty(), "No-op cleanup changed initial state");
    require(!std::filesystem::exists(expectedPath), "No-op cleanup created a directory");

    require(createCgroup(group, workspace.path, "group"), "Creation failed");
    require(group.path == expectedPath, "Creation constructed the wrong path");
    require(group.created, "Creation did not record ownership");
    require(std::filesystem::is_directory(group.path), "Directory was not created");
    if (realCgroup)
        require(std::filesystem::exists(group.path + "/cgroup.procs"),
                "Kernel did not provide cgroup.procs");

    require(!createCgroup(group, workspace.path, "other"), "Repeated creation must fail");
    require(group.created, "Repeated creation lost ownership");
    require(group.path == expectedPath, "Repeated creation replaced the owned path");
    require(!std::filesystem::exists(workspace.path + "/bankai_other"),
            "Repeated creation created another directory");

    // A different object must not adopt or delete a pre-existing directory.
    Cgroup other;
    require(!createCgroup(other, workspace.path, "group"),
            "Existing directory must not be adopted");
    require(!other.created, "Failed creation recorded ownership");
    require(cleanupCgroup(other), "Cleanup after failed creation must succeed");
    require(std::filesystem::is_directory(group.path),
            "Non-owner cleanup removed the existing directory");

    // A child directory prevents removal on both ordinary filesystems and cgroupfs.
    const std::string child = group.path + "/child";
    require(mkdir(child.c_str(), 0755) == 0, "Cannot create removal blocker");
    require(!cleanupCgroup(group), "Removal with a child directory must fail");
    require(group.created, "Failed cleanup lost ownership");
    require(std::filesystem::is_directory(group.path), "Failed cleanup removed directory");
    require(rmdir(child.c_str()) == 0, "Cannot remove removal blocker");

    require(cleanupCgroup(group), "Cleanup retry failed");
    require(!group.created, "Successful cleanup retained ownership");
    require(!std::filesystem::exists(group.path), "Cleanup left directory behind");
    require(cleanupCgroup(group), "Repeated cleanup must succeed");

    // A trailing separator must not change the generated path.
    require(createCgroup(group, workspace.path + "/", "group"),
            "Creation with a trailing parent separator failed");
    require(group.path == expectedPath, "Trailing separator changed the generated path");
    require(cleanupCgroup(group), "Cleanup after trailing-separator creation failed");

    Cgroup missing;
    require(!createCgroup(missing, workspace.path + "/missing", "group"),
            "Creation under a missing parent must fail");
    require(!missing.created, "Failed creation recorded ownership");
    require(cleanupCgroup(missing), "Cleanup after missing-parent failure must succeed");

    require(rmdir(workspace.path.c_str()) == 0, "Test workspace cleanup failed");
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 1 && argc != 3) {
        std::fprintf(stderr, "Usage: %s [--cgroup-parent PATH]\n", argv[0]);
        return 1;
    }

    try {
        const bool realCgroup = argc == 3;
        std::string parent = "/tmp";
        if (realCgroup) {
            require(std::string(argv[1]) == "--cgroup-parent", "Unknown option");
            parent = argv[2];
            struct statfs info {};
            if (statfs(parent.c_str(), &info) == -1) {
                std::perror("statfs cgroup parent");
                return 1;
            }
            require(info.f_type == CGROUP2_SUPER_MAGIC, "Parent must be on cgroup v2");
        }

        testNameValidation();
        testLifecycle(parent, realCgroup);
        std::printf("All lifecycle tests passed (%s)\n",
                    realCgroup ? "cgroup v2" : "temporary directories");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAIL: %s\n", error.what());
        return 1;
    }
}
