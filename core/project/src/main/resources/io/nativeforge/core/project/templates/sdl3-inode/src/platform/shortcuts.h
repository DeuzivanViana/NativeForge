#pragma once

#include <vector>

#include "browser/phone.h"

namespace inode::platform {

// The well-known folders of `root` that exist: Download, Pictures...
std::vector<browser::Volume> wellKnownFolders(const std::string& root);

// Adds a folder to a list of shortcuts if it exists.
void addShortcut(std::vector<browser::Volume>& shortcuts, std::string name, const std::string& path);

}  // namespace inode::platform
