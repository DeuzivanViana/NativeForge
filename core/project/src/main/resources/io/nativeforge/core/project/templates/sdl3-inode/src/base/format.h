// Numbers, sizes, dates and permissions as the screens show them.
#pragma once

#include <cstdint>
#include <string>

namespace inode {

std::string formatSize(uint64_t bytes);             // "1.4 MB", "512 B"
std::string formatCount(uint64_t value);            // "1,234,567"
std::string formatTime(int64_t unixSeconds);        // "2026-12-09 21:40", local time
std::string formatPermissions(uint32_t mode);       // "drwxr-x---", as ls -l
std::string formatOctal(uint32_t mode);             // "0750"
std::string formatDuration(double seconds);         // "0.8 s", "2 min 05 s"
// snprintf into a std::string.
std::string format(const char* pattern, ...) __attribute__((format(printf, 1, 2)));

}  // namespace inode
