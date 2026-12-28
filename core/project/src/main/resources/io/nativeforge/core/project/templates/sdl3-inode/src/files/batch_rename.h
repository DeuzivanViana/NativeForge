// Renaming many files with one rule. The names are planned first, so they can be shown and checked before any changes.
#pragma once

#include <string>
#include <vector>

#include "base/progress.h"

namespace inode::files {

struct RenameRule {
    std::string find = {}, replace = {};  // in the name, before the pattern; an empty `find` changes nothing
    // The new name without its extension: * is the old one, and ### a number with at least as many digits. Empty for *.
    std::string pattern = {};
    uint64_t first = 1;  // the number of the first file
};

struct Renaming {
    std::string from, to;  // paths
};

// Files keep their extension; `paths` are numbered in the order they come in.
std::vector<Renaming> planRenames(const std::vector<std::string>& paths, const RenameRule& rule);

// Fails when a name is not valid, is given twice, or belongs to a file that is not being renamed.
Status checkRenames(const std::vector<Renaming>& plan);

// Names may trade places (a -> b, b -> a). What fails keeps its old name.
void renameAll(const std::vector<Renaming>& plan, Progress& progress, Report& report);

}  // namespace inode::files
