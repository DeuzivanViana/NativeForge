#include "files/listing.h"

#include <dirent.h>
#include <sys/stat.h>
#include <sys/statvfs.h>

#include <cerrno>
#include <memory>

#include "files/path.h"

namespace inode::files {

namespace {

void fill(Item& item, const struct stat& info) {
    item.size = static_cast<uint64_t>(info.st_size);
    item.modified = info.st_mtime;
    item.mode = info.st_mode;
    item.owner = info.st_uid;
}

// lstat() first, so links are known as links; then stat() to see what they point at.
Status describe(const std::string& path, Item& item) {
    struct stat info;
    if (::lstat(path.c_str(), &info) != 0) return Status::fromErrno(std::string(nameOf(path)), errno);
    fill(item, info);
    item.directory = S_ISDIR(info.st_mode);
    if (S_ISLNK(info.st_mode)) {
        item.symlink = true;
        struct stat target;
        if (::stat(path.c_str(), &target) == 0) {
            item.directory = S_ISDIR(target.st_mode);
            item.size = static_cast<uint64_t>(target.st_size);
        } else {
            item.broken = true;
        }
    }
    return Status::success();
}

}  // namespace

Status list(const std::string& folder, bool showHidden, std::vector<Item>& out) {
    out.clear();
    std::unique_ptr<DIR, int (*)(DIR*)> dir(::opendir(folder.c_str()), ::closedir);
    if (!dir) return Status::fromErrno("Cannot open " + folder, errno);
    while (dirent* entry = ::readdir(dir.get())) {
        std::string_view name = entry->d_name;
        if (name == "." || name == "..") continue;
        if (!showHidden && name[0] == '.') continue;
        Item item;
        item.name = name;
        if (!describe(join(folder, name), item).ok()) {
            // Gone already, or not even lstat() is allowed: show it with what readdir() knows.
            item.directory = entry->d_type == DT_DIR;
        }
        out.push_back(std::move(item));
    }
    return Status::success();
}

Status stat(const std::string& path, Item& out) {
    out = Item{};
    out.name = nameOf(path);
    return describe(path, out);
}

bool spaceOf(const std::string& path, Space& space) {
    struct statvfs info;
    if (::statvfs(path.c_str(), &info) != 0) return false;
    space.total = static_cast<uint64_t>(info.f_blocks) * info.f_frsize;
    space.free = static_cast<uint64_t>(info.f_bavail) * info.f_frsize;
    return true;
}

}  // namespace inode::files
