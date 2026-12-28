#pragma once

#include <string>
#include <string_view>

#include "base/status.h"

namespace inode::files {

std::string join(std::string_view folder, std::string_view name);
std::string parentOf(std::string_view path);    // "/a/b" -> "/a", "/a" -> "/"
std::string_view nameOf(std::string_view path);  // "/a/b.txt" -> "b.txt"
std::string extensionOf(std::string_view name);  // "b.TXT" -> "txt", "archive.tar.gz" -> "gz"
// True when `path` is `folder` itself or somewhere inside it.
bool isInside(std::string_view path, std::string_view folder);
// Rejects names a single file cannot have: empty, ".", "..", or containing '/' or NUL.
Status checkName(std::string_view name);
bool exists(const std::string& path);  // a link counts, whatever it points at
// "name (2).ext", the first such name that does not exist in `folder` yet.
std::string uniqueName(const std::string& folder, std::string_view name);

}  // namespace inode::files
