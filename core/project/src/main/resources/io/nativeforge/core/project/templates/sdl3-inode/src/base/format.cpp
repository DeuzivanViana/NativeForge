#include "base/format.h"

#include <sys/stat.h>

#include <cstdarg>
#include <cstdio>
#include <ctime>

namespace inode {

std::string format(const char* pattern, ...) {
    char small[256];
    va_list args;
    va_start(args, pattern);
    va_list copy;
    va_copy(copy, args);
    int length = std::vsnprintf(small, sizeof small, pattern, args);
    va_end(args);
    std::string out;
    if (length < 0) {
        va_end(copy);
        return out;
    }
    if (static_cast<size_t>(length) < sizeof small) {
        out.assign(small, static_cast<size_t>(length));
    } else {
        out.resize(static_cast<size_t>(length));
        std::vsnprintf(out.data(), out.size() + 1, pattern, copy);
    }
    va_end(copy);
    return out;
}

std::string formatSize(uint64_t bytes) {
    static const char* const units[] = {"B", "KB", "MB", "GB", "TB", "PB"};
    if (bytes < 1024) return format("%llu B", static_cast<unsigned long long>(bytes));
    double value = static_cast<double>(bytes);
    int unit = 0;
    while (value >= 1024.0 && unit < 5) {
        value /= 1024.0;
        unit++;
    }
    return format(value < 10 ? "%.2f %s" : value < 100 ? "%.1f %s" : "%.0f %s", value, units[unit]);
}

std::string formatCount(uint64_t value) {
    std::string digits = std::to_string(value), out;
    for (size_t i = 0; i < digits.size(); i++) {
        if (i > 0 && (digits.size() - i) % 3 == 0) out += ',';
        out += digits[i];
    }
    return out;
}

std::string formatTime(int64_t unixSeconds) {
    if (unixSeconds <= 0) return "-";
    time_t when = static_cast<time_t>(unixSeconds);
    struct tm local {};
    if (localtime_r(&when, &local) == nullptr) return "-";
    char text[32];
    std::strftime(text, sizeof text, "%Y-%m-%d %H:%M", &local);
    return text;
}

std::string formatPermissions(uint32_t mode) {
    std::string out(10, '-');
    if (S_ISDIR(mode)) out[0] = 'd';
    else if (S_ISLNK(mode)) out[0] = 'l';
    else if (S_ISCHR(mode)) out[0] = 'c';
    else if (S_ISBLK(mode)) out[0] = 'b';
    else if (S_ISFIFO(mode)) out[0] = 'p';
    else if (S_ISSOCK(mode)) out[0] = 's';
    const char* letters = "rwxrwxrwx";
    for (int i = 0; i < 9; i++) {
        if (mode & (1u << (8 - i))) out[static_cast<size_t>(i + 1)] = letters[i];
    }
    // setuid, setgid and sticky show in the execute columns, as ls does.
    if (mode & S_ISUID) out[3] = (mode & S_IXUSR) ? 's' : 'S';
    if (mode & S_ISGID) out[6] = (mode & S_IXGRP) ? 's' : 'S';
    if (mode & S_ISVTX) out[9] = (mode & S_IXOTH) ? 't' : 'T';
    return out;
}

std::string formatOctal(uint32_t mode) {
    return format("%04o", mode & 07777);
}

std::string formatDuration(double seconds) {
    if (seconds < 60) return format("%.1f s", seconds);
    int whole = static_cast<int>(seconds);
    if (whole < 3600) return format("%d min %02d s", whole / 60, whole % 60);
    return format("%d h %02d min", whole / 3600, whole / 60 % 60);
}

}  // namespace inode
