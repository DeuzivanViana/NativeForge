#pragma once

#include <string>
#include <vector>

#include "base/progress.h"

namespace inode::files {

struct Checksum {
    std::string algorithm, value;
};

// Every checksum of codec::standardDigests(), reading the file once.
Status checksums(const std::string& path, std::vector<Checksum>& out, Progress& progress);

}  // namespace inode::files
