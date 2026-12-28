#include "browser/file_rows.h"

#include <sys/stat.h>
#include <unistd.h>

#include <climits>

#include "base/format.h"
#include "files/path.h"

namespace inode::browser {
namespace {

std::string linkTarget(const std::string& path) {
    char target[PATH_MAX];
    const ssize_t length = ::readlink(path.c_str(), target, sizeof target);
    return length > 0 ? std::string(target, static_cast<size_t>(length)) : "?";
}

}  // namespace

Row rowOf(const files::Item& item, const std::string& path) {
    Row row;
    row.name = item.name;
    row.id = path;
    row.directory = item.directory;
    row.symlink = item.symlink;
    row.broken = item.broken;
    row.size = item.size;
    row.modified = item.modified;
    row.kind = files::kindOf(item.name, item.directory);
    row.detail = formatPermissions(item.mode) + "  " + formatTime(item.modified);
    if (item.symlink) row.detail += item.broken ? "  broken link" : "  link";
    return row;
}

Facts factsOf(const std::string& path) {
    files::Item item;
    if (const Status status = files::stat(path, item); !status.ok()) return {{"Error", status.message()}};
    struct stat info {};
    ::lstat(path.c_str(), &info);
    Facts facts = {{"Name", item.name}, {"Folder", files::parentOf(path)}};
    if (item.symlink) {
        facts.push_back({"Link to", linkTarget(path)});
        if (item.broken) facts.push_back({"Target", "missing (broken link)"});
    }
    const files::Kind kind = files::kindOf(item.name, item.directory);
    facts.push_back({"Type", files::kindName(kind == files::Kind::Other ? files::sniff(path) : kind)});
    if (!item.directory) facts.push_back({"Size", formatSize(item.size) + "  (" + formatCount(item.size) + " bytes)"});
    facts.push_back({"Modified", formatTime(info.st_mtime)});
    facts.push_back({"Accessed", formatTime(info.st_atime)});
    facts.push_back({"Changed", formatTime(info.st_ctime)});
    facts.push_back({"Permissions", formatPermissions(info.st_mode) + "  " + formatOctal(info.st_mode)});
    facts.push_back({"Owner", format("uid %u, gid %u", static_cast<unsigned>(info.st_uid), static_cast<unsigned>(info.st_gid))});
    facts.push_back({"Inode", format("%llu on device %llu, %llu links", static_cast<unsigned long long>(info.st_ino),
                                     static_cast<unsigned long long>(info.st_dev), static_cast<unsigned long long>(info.st_nlink))});
    return facts;
}

}  // namespace inode::browser
