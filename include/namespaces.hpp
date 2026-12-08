#pragma once

#include <string>
#include <sys/types.h>

struct ContainerArgs {
    std::string hostname;
    int pipeRead;
    int pipeWrite;
    std::string rootfs{}; // Empty selects a fresh minimal rootfs.
    int userSync[2]{-1, -1};
};

/// I guess these are the interfaces 
pid_t createContainer(ContainerArgs& args);
int containerMain(void* args);
void configureHostname(const std::string& name);
void configureMounts(const std::string& rootfs = {});
void executeShell(const char* shell = "/bin/sh");

// Complete the user-ID mapping after the child prepares its rootfs.
bool mapContainerUser(ContainerArgs& args, pid_t pid);
void closeUserSync(ContainerArgs& args);
