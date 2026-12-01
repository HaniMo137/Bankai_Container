

#include <unistd.h>
#include <sys/mount.h>



int containerMain(void* arg) {
    auto* args = static_cast<ContainerArgs*>(arg);

    close(args->pipeWrite);

    char signal;

    if (read(args->pipeRead, &signal, 1) != 1) {
        close(args->pipeRead);
        return 1;
    }

    close(args->pipeRead);

    configureHostname(args->hostname);
    configureMounts();
    executeShell();

    return 1;
}

// detahces from the previous hostname and defines the name of the new isolated hostname i guess 
void configureHostname(const std::string& name) {
    if (sethostname(name.c_str(), name.size()) == -1) {
        perror("sethostname");
        _exit(1);
    }
}


void configureMounts() {
    // We be using MS_PRIVATE to prevent changes from propagating to the host system, and MS_REC to apply it recursively to all mounts.
    if (mount(nullptr, "/", nullptr, MS_REC | MS_PRIVATE, nullptr) == -1) {
        perror("mount propagation");
        _exit(1);
    }
    // be mounting the proc filesystem to /proc in the new namespace.
    // This is necessary for many system utilities to function correctly, 
    // as they rely on /proc to access process and system information.
    if (mount("proc", "/proc", "proc", 0, nullptr) == -1) {
        perror("mount proc");
        _exit(1);
    }
}