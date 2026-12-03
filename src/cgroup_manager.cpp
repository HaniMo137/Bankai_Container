#include "cgroup_manager.hpp"

#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>

bool createCgroup(Cgroup& group){
    // Regect repeated calls
    if (group.created){
        std::fprintf(stderr, "The Cgroup is already created :P \n");
        return false;
    }
    //Create the group
    //group.path.c_str() converts C++ std::string into null-terminated
    //character string that mkdir expects 
    // 0755 : permissions (read/write/enter for owner), (read/enter for others)
    if (mkdir(group.path.c_str(), 0755) == 0){
        group.created = true;
        return true;
    }
    else{
        // Failure
        perror(group.path.c_str());
        return false;
    }
}

bool cleanupCgroup(Cgroup& group){
    // Directory isn't created 
    if (!group.created)
        return true;
    // Removing the directory
    if (rmdir(group.path.c_str()) == 0){
        group.created = false;
        return true;
    }
    else{
        // Failure
        perror(group.path.c_str());
        return false;
    }
}