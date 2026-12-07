#pragma once

#include <string>
#include <sys/types.h>

struct ContainerArgs {
    std::string hostname;
    int pipeRead;
    int pipeWrite;
    std::string rootfs{}; // Empty selects a fresh minimal rootfs.
};

/// I guess these are the interfaces 
pid_t createContainer(ContainerArgs& args);
int containerMain(void* args);
void configureHostname(const std::string& name);
void configureMounts(const std::string& rootfs = {});
void executeShell(const char* shell = "/bin/sh");
