#pragma once

#include <string>

struct Cgroup {
    std::string path; // Full path such as : /sys/fs/cgroup/bankai_test
    bool created = false; // Records if the object created successfully the cgroup directory
};

/// Not a guess, those are the interfaces :)
bool createCgroup(Cgroup& group, const std::string& parent, const std::string& name);
bool cleanupCgroup(Cgroup& group);
bool isValidCgroupName(const std::string& name);