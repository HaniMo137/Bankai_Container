#include "cgroup_manager.hpp"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <unistd.h>

namespace {

bool expect(bool condition, const char* message) {
    if (!condition)
        std::fprintf(stderr, "FAIL: %s\n", message);
    return condition;
}

std::string readControlFile(const std::string& path) {
    std::ifstream file(path);
    std::string line;
    std::getline(file, line);
    return line;
}

bool validationTest() {
    Cgroup group;
    return expect(!setMemoryLimit(group, 50), "Uncreated cgroup accepted") &
           expect(!setCpuLimit(group, 50), "Uncreated cgroup accepted") &
           expect(!enableResourceControllers("/tmp"), "Ordinary filesystem accepted");
}

bool realTest(const std::string& parent) {
    if (!validateCgroupParent(parent))
        return false;

    std::string workspace = parent + "/bankai_resources_XXXXXX";
    if (!mkdtemp(workspace.data())) {
        std::perror("mkdtemp cgroup workspace");
        return false;
    }

    Cgroup group;
    bool ok = enableResourceControllers(workspace) &&
              createCgroup(group, workspace, "limits");
    if (ok) {
        const std::string memory = group.path() + "/memory.max";
        const std::string cpu = group.path() + "/cpu.max";
        const std::string swap = group.path() + "/memory.swap.max";
        ok &= expect(setMemoryLimit(group, 50), "Set memory limit");
        ok &= expect(setCpuLimit(group, 25), "Set CPU limit");
        ok &= expect(readControlFile(memory) == "52428800", "50 MiB readback");
        ok &= expect(readControlFile(swap) == "0", "Swap disabled");
        ok &= expect(readControlFile(cpu) == "25000 100000", "25% CPU readback");
        ok &= expect(!setMemoryLimit(group, 0), "Zero memory accepted");
        ok &= expect(!setMemoryLimit(group, -1), "Negative memory accepted");
        ok &= expect(!setCpuLimit(group, 0), "Zero CPU accepted");
        ok &= expect(!setCpuLimit(group, -1), "Negative CPU accepted");
        ok &= expect(!setCpuLimit(group, 101), "CPU above 100 accepted");
        ok &= expect(readControlFile(memory) == "52428800", "Invalid memory changed limit");
        ok &= expect(readControlFile(cpu) == "25000 100000", "Invalid CPU changed limit");
        ok &= expect(setMemoryLimit(group, 128), "Update memory limit");
        ok &= expect(readControlFile(memory) == "134217728", "128 MiB readback");
        ok &= expect(readControlFile(swap) == "0", "Swap remains disabled");
        ok &= expect(setCpuLimit(group, 100), "Set CPU upper bound");
        ok &= expect(readControlFile(cpu) == "100000 100000", "100% CPU readback");
        ok &= expect(setCpuLimit(group, 1), "Set CPU lower bound");
        ok &= expect(readControlFile(cpu) == "1000 100000", "1% CPU readback");
    }
    if (!cleanupCgroup(group))
        ok = false;
    if (rmdir(workspace.c_str()) == -1) {
        std::perror("rmdir cgroup workspace");
        ok = false;
    }
    return ok;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 1 && (argc != 3 || std::string(argv[1]) != "--cgroup-parent")) {
        std::fprintf(stderr, "Usage: %s [--cgroup-parent PATH]\n", argv[0]);
        return 1;
    }
    if (!validationTest())
        return 1;
    if (argc == 3 && !realTest(argv[2]))
        return 1;
    std::puts(argc == 3 ? "Resource limit readback tests passed" :
                          "Resource validation tests passed");
    return 0;
}
