#include "cgroup_manager.hpp"

#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>
#include <filesystem>

// allowed characters in the cgroup name
constexpr char CHARS[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-";

const std::string& Cgroup::path() const {
    return Cgroup::path_;
}

bool Cgroup::created() const {
    return Cgroup::created_;
}

bool createCgroup(Cgroup& group, const std::string& parent, const std::string& name){
    // Regect repeated calls
    if (group.created_){
        std::fprintf(stderr, "The Cgroup is already created :P \n");
        return false;
    }
    if (!isValidCgroupName(name)){
        std::fprintf(stderr, "Nice try but Invalid name -_- \n");
        return false;
    }
    group.path_ = (std::filesystem::path(parent) / ("bankai_" + name)).string();
    //Create the group
    //group.path.c_str() converts C++ std::string into null-terminated
    //character string that mkdir expects 
    // 0755 : permissions (read/write/enter for owner), (read/enter for others)
    if (mkdir(group.path_.c_str(), 0755) == 0){
        group.created_ = true;
        return true;
    }
    else{
        // Failure
        perror(group.path_.c_str());
        return false;
    }
}

bool cleanupCgroup(Cgroup& group){
    // Directory isn't created 
    if (!group.created_)
        return true;
    // Removing the directory
    if (rmdir(group.path_.c_str()) == 0){
        group.created_ = false;
        return true;
    }
    else{
        // Failure
        perror(group.path_.c_str());
        return false;
    }
}

bool isValidCgroupName(const std::string& name) {
    // Reject empty names
    if (name.empty())
        return false;
    // Find_first_not_of returns the position of the first invalid character that doesn't belong to the allowrd chars
    // If none is found it should return std::string::npos  
    if (name.find_first_not_of(CHARS) != std::string::npos )
        return false;
    return true;
}