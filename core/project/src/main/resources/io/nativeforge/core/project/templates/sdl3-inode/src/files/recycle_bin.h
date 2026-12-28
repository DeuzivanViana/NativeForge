#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "base/progress.h"

namespace inode::files {

// Deleted files that can still come back. Each volume keeps its own bin in a hidden folder at its root, so throwing
// something away is a rename: instant, whatever its size, and it needs no extra space.
//
//   <volume>/.inode-bin/files/<id>  the item itself
//   <volume>/.inode-bin/info/<id>   its original path
class RecycleBin {
public:
    // `volumes`: the roots of the storage, such as /storage/emulated/0 and an SD card.
    explicit RecycleBin(std::vector<std::string> volumes) : volumes_(std::move(volumes)) {}

    struct Item {
        std::string stored;    // where it is now
        std::string original;  // where it was
        int64_t deleted = 0;   // when, in Unix time
    };

    // False for paths outside every volume, inside a bin, or that are a volume: those can only be deleted for good.
    bool accepts(const std::string& path) const;
    Status put(const std::vector<std::string>& paths, Progress& progress, Report& report) const;
    // Newest first.
    std::vector<Item> items() const;
    // Back to where they were, under another name if theirs is taken.
    Status restore(const std::vector<std::string>& stored, Progress& progress, Report& report) const;
    // Deletes them for good.
    Status erase(const std::vector<std::string>& stored, Progress& progress, Report& report) const;

private:
    std::optional<std::string> volumeOf(const std::string& path) const;
    Status putOne(const std::string& path, const std::string& volume) const;
    Status restoreOne(const std::string& stored) const;

    std::vector<std::string> volumes_;
};

}  // namespace inode::files
