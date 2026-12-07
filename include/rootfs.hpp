#pragma once

#include <string>

// Call inside the child's private mount namespace, before mounting /proc.
void switchRootfs(const std::string& rootfs);

void createMinimalRootfs();
