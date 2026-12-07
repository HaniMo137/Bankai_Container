#pragma once

#include <string>
#include <sys/types.h>

struct Cgroup {
public: // what can be used outside the class
    Cgroup() = default; // well allowing grp for an empty declaration
    Cgroup(const Cgroup&) = delete; //Forbids creating a copy of our object
    Cgroup& operator = (const Cgroup&) = delete; // Forbids copying into an existing object
    const std::string& path() const; // Path getter
    bool created() const; // Created getter 
private:
    std::string path_; // Full path such as : /sys/fs/cgroup/bankai_test
    bool created_ = false;  // Records if the object created successfully the cgroup directory
    // friend allows the following functions to update the private fields
    friend bool createCgroup(Cgroup& group, const std::string& parent,const std::string& name);
    friend bool cleanupCgroup(Cgroup& group);
};

/// Not a guess, those are the interfaces :)
bool createCgroup(Cgroup& group, const std::string& parent, const std::string& name);
bool cleanupCgroup(Cgroup& group);
bool isValidCgroupName(const std::string& name);
bool validateCgroupParent(const std::string& parent);
bool attachPid(const Cgroup& group, pid_t pid);
bool enableResourceControllers(const std::string& parent);
bool setMemoryLimit(const Cgroup& group, int memoryMB);
bool setCpuLimit(const Cgroup& group, int cpuPercent);
