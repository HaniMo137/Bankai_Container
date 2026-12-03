#pragma once

#include <string>

struct Cgroup {
    std::string path; // Full path such as : /sys/fs/cgroup/bankai_test
    bool created = false; // Records if the object created successfully the cgroup directory
};

/// Not a guess, those are the interfaces :)
bool createCgroup(Cgroup& group);
bool cleanupCgroup(Cgroup& group);