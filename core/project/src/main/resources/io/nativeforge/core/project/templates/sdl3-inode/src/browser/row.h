#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "files/kind.h"

namespace inode::browser {

// One line of a pane, wherever it comes from.
struct Row {
    std::string name;    // what is shown
    std::string id;      // tells it from every other row of the place: the path of a file, or of an archive entry
    std::string detail;  // the small line under the name
    bool directory = false, symlink = false, broken = false;
    uint64_t size = 0;
    int64_t modified = 0;
    files::Kind kind = files::Kind::Other;
};

// Labels and values, for the information sheets.
struct Fact {
    std::string label, value;
};
using Facts = std::vector<Fact>;

}  // namespace inode::browser
