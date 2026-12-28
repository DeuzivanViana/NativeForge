#pragma once

#include <string>

namespace inode::platform {

std::string readClipboard();
void writeClipboard(const std::string& text);

}  // namespace inode::platform
