// What is in a folder, and how much room is left where it is.
#pragma once

#include <sys/types.h>

#include <cstdint>
#include <string>
#include <vector>

#include "base/status.h"

namespace inode::files {

struct Item {
    std::string name;
    bool directory = false;
    bool symlink = false;
    bool broken = false;  // a link whose target is gone
    uint64_t size = 0;
    int64_t modified = 0;
    uint32_t mode = 0;    // st_mode: type and permission bits
    uid_t owner = 0;
};

Status list(const std::string& folder, bool showHidden, std::vector<Item>& out);
Status stat(const std::string& path, Item& out);

struct Space {
    uint64_t total = 0, free = 0;
};
bool spaceOf(const std::string& path, Space& space);

}  // namespace inode::files
