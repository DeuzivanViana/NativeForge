#pragma once

#include <string>

namespace kortavo {

// The SHA-256 of a file as 64 hexadecimal digits, to know a download by. Empty when it cannot be read.
std::string sha256Of(const std::string& path);

}  // namespace kortavo
