#include "cgroup_manager.hpp"

// Bruh a bunch of unusual libraries
#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>
#include <filesystem>
#include <fcntl.h>
#include <linux/magic.h>
#include <sys/vfs.h>
#include <cerrno>

// allowed characters in the cgroup name
constexpr char CHARS[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-";

const std::string& Cgroup::path() const {
    return Cgroup::path_;
}

bool Cgroup::created() const {
    return Cgroup::created_;
}

bool createCgroup(Cgroup& group, const std::string& parent, const std::string& name){
    // Reject repeated calls
    if (group.created_){
        std::fprintf(stderr, "The Cgroup is already created :P \n");
        return false;
    }
    if (!isValidCgroupName(name)){
        std::fprintf(stderr, "Nice try but Invalid group name -_- \n");
        return false;
    }
    
    if (!validateCgroupParent(parent))
        return false;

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

bool validateCgroupParent(const std::string& parent) {
    // A C string ends at its first null byte, so reject embedded nulls before (same logic as find_first_not_of)
    // passing a std::string path to a syscall.
    if (parent.empty() || parent.find('\0') != std::string::npos ||
        !std::filesystem::path(parent).is_absolute()) {
        std::fprintf(stderr, "Nice try but Cgroup parent must be an absolute, non-empty path without null bytes :P\n");
        return false;
    }

    // Remove trailing / so a final symlink cannot bypass O_NOFOLLOW
    std::string path = parent;
    while (path.size() > 1 && path.back() == '/') //simply check if size bigger than 1 to remove the trailing /
        path.pop_back();

    // O_NOFOLLOW rejects symlinks , O_CLOEXEC prevents the handler fd from surviving execve()
    // In other words it prevents forked processes from accessing this handler
    const int fd = open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (fd == -1) {
        std::perror("open cgroup parent");
        return false;
    }

    struct statfs info {};
    bool valid = false;
    // Check which filesystem contains it
    if (fstatfs(fd, &info) == -1) {
        // Report this failure before close() can change errno.
        std::perror("fstatfs cgroup parent");
    } else {
        valid = info.f_type == CGROUP2_SUPER_MAGIC; // Compare the filesystem info.f_type against the identifier of cgroup v2 
        if (!valid)
            std::fprintf(stderr, "Parent is not on cgroup v2: %s\n", path.c_str());
    }

    // Closing the handle
    if (close(fd) == -1) {
        std::perror("close cgroup parent");
        return false;
    }

    return valid;
}

bool attachPid(const Cgroup& group, pid_t pid) {
    // Reject if group.created() is false.
    if (!group.created()){
        std::fprintf(stderr, "Group not created\n");
        return false;
    }
    // Reject if pid <= 0.
    if (pid <= 0){
        std::fprintf(stderr, "Invalid Process \n");
        return false;
    }
    // File opening and writing come next.
    const std::string procsPath = group.path() + "/cgroup.procs";
    // No O_CREAT cus the kernel must already provide us this file
    int fd = open(procsPath.c_str(),
              O_WRONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd == -1){
        std::perror("Attaching process , file opening failed");
        return false;
    }
    const std::string value = std::to_string(pid) + "\n"; // convert the pid to text, to write it in the cgroup file
    
    ssize_t written;
    do {
        written = write(fd, value.c_str(), value.size()); // writing
    } while (written == -1 && errno == EINTR);

    bool attached = false;
    // written is size of bytes written , when -1 means it failed , and less than value.size() means write isn't complete
    if (written == -1){
        std::perror("Writing failed");
    } else if (static_cast<std::size_t>(written) != value.size()) {
        // Each write is a PID command; do not retry a remaining suffix :)
        std::fprintf(stderr, "Incomplete PID write to %s\n", procsPath.c_str());
    } else {
        attached = true;
    }

    if (close(fd) == -1) {
        std::perror("close cgroup.procs");
        return false;
    }
    return attached;
}
