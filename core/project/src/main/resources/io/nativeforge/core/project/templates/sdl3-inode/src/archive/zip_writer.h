#pragma once

#include <string>
#include <vector>

#include "base/progress.h"

namespace inode::archive {

// Writes `sources` (files, and folders with everything inside) into a new ZIP at `target`, compressed with DEFLATE
// unless the files are compressed already. The file only gets its name once it is complete. Symbolic links and
// special files are left out.
Status createZip(const std::vector<std::string>& sources, const std::string& target, Progress& progress, Report& report);

}  // namespace inode::archive
