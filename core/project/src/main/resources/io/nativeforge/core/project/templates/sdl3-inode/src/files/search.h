#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "base/progress.h"

namespace inode::files {

struct Query {
    std::string name = {};      // part of a name, or a pattern with * and ?; empty for any
    std::string contents = {};  // text inside the file; empty for any. With it, only files are found
    bool matchCase = false;
    bool subfolders = true;
    bool hidden = false;
};

// More than this is not a list anyone reads; the search stops there.
constexpr size_t kMostResults = 5000;

// The paths below `folder` that match, folders and files. What cannot be read is passed over, and links are not
// followed. After a cancel `found` holds the results so far.
Status search(const std::string& folder, const Query& query, std::vector<std::string>& found, Progress& progress);

// Whether a whole name fits a pattern where * is any text and ? any one character.
bool matchesPattern(std::string_view name, std::string_view pattern);

}  // namespace inode::files
