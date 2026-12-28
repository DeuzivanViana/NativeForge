#pragma once

#include <string>
#include <string_view>

namespace inode::files {

enum class Kind { Folder, Image, Text, Code, Archive, Package, Audio, Video, Document, Executable, Other };

Kind kindOf(std::string_view name, bool directory);
// The short label on a file's icon: its extension in capitals ("PNG", "APK"), or a dash.
std::string badgeOf(std::string_view name);
// A closer look at the first bytes, for files whose name says nothing (no or odd extension).
Kind sniff(const std::string& path);
const char* kindName(Kind kind);

}  // namespace inode::files
