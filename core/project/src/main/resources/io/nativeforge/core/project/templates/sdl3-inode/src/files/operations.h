// Changing files and folders. Long operations take a Progress, so they can run on a worker thread, report how
// far they got and stop when cancelled.
#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "base/progress.h"

namespace inode::files {

// What to do when a file being copied, moved or extracted already exists at the destination.
enum class Conflict { Overwrite, Skip, KeepBoth };

Status makeFolder(const std::string& path);
Status makeFolders(const std::string& path);  // mkdir -p
Status makeFile(const std::string& path);
Status rename(const std::string& from, const std::string& to);
// Gives a file new contents, keeping its permissions. They are written beside it and take its place when complete, so
// there is always a whole file. Through a link, the file it leads to changes.
Status saveFile(const std::string& path, std::string_view contents);

// Calls `visit(path)` for every entry of a folder, which it may change; stops at the first failure.
Status forEachChild(const std::string& folder, const std::function<Status(const std::string&)>& visit);

struct Totals {
    uint64_t bytes = 0, files = 0, folders = 0, links = 0;
};
// Adds up sizes below `paths` without following links.
Status measure(const std::vector<std::string>& paths, Totals& totals, Progress& progress);

// Names of `sources` that already exist in `destination`.
std::vector<std::string> conflicts(const std::vector<std::string>& sources, const std::string& destination);

Status copy(const std::vector<std::string>& sources, const std::string& destination, Conflict conflict,
            Progress& progress, Report& report);
// Copies one file or folder to `target`, a path that does not exist yet.
Status copyAs(const std::string& source, const std::string& target, Progress& progress, Report& report);
// rename() when source and destination are on the same file system (instant), else copy and delete.
Status move(const std::vector<std::string>& sources, const std::string& destination, Conflict conflict,
            Progress& progress, Report& report);
Status remove(const std::vector<std::string>& paths, Progress& progress, Report& report);

}  // namespace inode::files
