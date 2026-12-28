#include "files/path.h"

#include <sys/stat.h>

#include <cerrno>

#include "base/utf8.h"

namespace inode::files {

std::string join(std::string_view folder, std::string_view name) {
    std::string out(folder);
    if (out.empty() || out.back() != '/') out += '/';
    out += name;
    return out;
}

std::string parentOf(std::string_view path) {
    size_t slash = path.find_last_of('/');
    if (slash == std::string_view::npos) return ".";
    if (slash == 0) return "/";
    return std::string(path.substr(0, slash));
}

std::string_view nameOf(std::string_view path) {
    size_t slash = path.find_last_of('/');
    return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

std::string extensionOf(std::string_view name) {
    size_t dot = name.find_last_of('.');
    if (dot == std::string_view::npos || dot == 0 || dot + 1 == name.size()) return {};
    return toLower(name.substr(dot + 1));
}

bool isInside(std::string_view path, std::string_view folder) {
    if (folder == "/") return !path.empty() && path[0] == '/';
    if (path.size() < folder.size() || path.compare(0, folder.size(), folder) != 0) return false;
    return path.size() == folder.size() || path[folder.size()] == '/';
}

Status checkName(std::string_view name) {
    if (name.empty()) return Status::failure("The name is empty");
    if (name == "." || name == "..") return Status::failure("\".\" and \"..\" are reserved names");
    if (name.find('/') != std::string_view::npos) return Status::failure("A name cannot contain '/'");
    if (name.find('\0') != std::string_view::npos) return Status::failure("A name cannot contain NUL");
    if (name.size() > 255) return Status::failure("The name is longer than 255 bytes");
    return Status::success();
}

bool exists(const std::string& path) {
    struct stat info;
    return ::lstat(path.c_str(), &info) == 0;
}

std::string uniqueName(const std::string& folder, std::string_view name) {
    size_t dot = name.find_last_of('.');
    if (dot == std::string_view::npos || dot == 0) dot = name.size();
    // Keep ".tar.gz" together: "backup (2).tar.gz", not "backup.tar (2).gz".
    if (dot > 4 && toLower(name.substr(dot - 4, 4)) == ".tar") dot -= 4;
    std::string_view stem = name.substr(0, dot), extension = name.substr(dot);
    std::string candidate(name);
    for (int number = 2; exists(join(folder, candidate)) && number < 10000; number++) {
        candidate = std::string(stem) + " (" + std::to_string(number) + ")" + std::string(extension);
    }
    return candidate;
}

}  // namespace inode::files
