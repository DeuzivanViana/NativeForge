#pragma once

#include <string_view>

namespace inode::files {

// Compares names "naturally" (file2 before file10), ignoring case. Never 0 for different names.
int naturalCompare(std::string_view a, std::string_view b);

}  // namespace inode::files
