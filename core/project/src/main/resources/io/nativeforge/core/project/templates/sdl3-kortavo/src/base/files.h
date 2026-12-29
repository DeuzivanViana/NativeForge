#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "base/status.h"

namespace kortavo::files {

bool exists(const std::string& path);
std::optional<std::string> read(const std::string& path);
// Written under another name first and renamed when complete, so a full disk or a crash never leaves half a file.
Status write(const std::string& path, std::string_view contents);

std::string join(const std::string& folder, std::string_view name);
// "holiday.mp4" of "/a/b/holiday.mp4".
std::string nameOf(const std::string& path);
// "holiday" of it.
std::string stemOf(const std::string& path);
// "holiday.mp4", or "holiday 2.mp4" when there is one already, in `folder`.
std::string freePath(const std::string& folder, const std::string& name);

}  // namespace kortavo::files
