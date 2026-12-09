// Status, Progress and the text formatting every screen uses.
#include "common.h"

#include <sys/stat.h>

#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace inode {

Status Status::failure(std::string message) {
    Status status;
    status.failed_ = true;
    status.message_ = message.empty() ? "Failed" : std::move(message);
    return status;
}

Status Status::fromErrno(std::string_view what, int error) {
    return failure(std::string(what) + ": " + std::strerror(error));
}

Status Status::cancelled() {
    Status status = failure("Cancelled");
    status.cancelled_ = true;
    return status;
}

void Progress::setTotals(uint64_t bytes, uint64_t items) {
    totalBytes_.store(bytes);
    totalItems_.store(items);
}

void Progress::restart() {
    bytes_.store(0);
    items_.store(0);
    totalBytes_.store(0);
    totalItems_.store(0);
}

void Progress::setCurrent(std::string_view name) {
    std::lock_guard lock(mutex_);
    current_.assign(name);
}

Progress::Snapshot Progress::snapshot() const {
    Snapshot s;
    s.bytes = bytes_.load(std::memory_order_relaxed);
    s.totalBytes = totalBytes_.load(std::memory_order_relaxed);
    s.items = items_.load(std::memory_order_relaxed);
    s.totalItems = totalItems_.load(std::memory_order_relaxed);
    std::lock_guard lock(mutex_);
    s.current = current_;
    return s;
}

void Report::fail(const Status& status) {
    failed++;
    if (firstError.empty()) firstError = status.message();
}

// ---------------------------------------------------------------- formatting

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

// ---------------------------------------------------------------- UTF-8

bool isValidUtf8(std::string_view text) {
    for (size_t i = 0; i < text.size();) {
        auto c = static_cast<unsigned char>(text[i]);
        size_t extra;
        if (c < 0x80) extra = 0;
        else if (c >= 0xC2 && c <= 0xDF) extra = 1;
        else if (c >= 0xE0 && c <= 0xEF) extra = 2;
        else if (c >= 0xF0 && c <= 0xF4) extra = 3;
        else return false;  // a continuation byte, an overlong start or beyond U+10FFFF
        if (extra > text.size() - i - 1) return false;
        for (size_t k = 1; k <= extra; k++) {
            if ((static_cast<unsigned char>(text[i + k]) & 0xC0) != 0x80) return false;
        }
        i += extra + 1;
    }
    return true;
}

std::string cp437ToUtf8(std::string_view bytes) {
    // The upper half of code page 437, the character set of MS-DOS and of ZIP names without the UTF-8 flag.
    static const char16_t high[128] = {
        0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7, 0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
        0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9, 0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192,
        0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA, 0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
        0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556, 0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
        0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F, 0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
        0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B, 0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
        0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4, 0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229,
        0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248, 0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0,
    };
    std::string out;
    out.reserve(bytes.size() * 2);
    for (char ch : bytes) {
        auto c = static_cast<unsigned char>(ch);
        char16_t code = c < 0x80 ? c : high[c - 0x80];
        if (code < 0x80) {
            out += static_cast<char>(code);
        } else if (code < 0x800) {
            out += static_cast<char>(0xC0 | (code >> 6));
            out += static_cast<char>(0x80 | (code & 0x3F));
        } else {
            out += static_cast<char>(0xE0 | (code >> 12));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code & 0x3F));
        }
    }
    return out;
}

size_t utf8Start(std::string_view text, size_t index) {
    if (index >= text.size()) return text.size();
    while (index > 0 && (static_cast<unsigned char>(text[index]) & 0xC0) == 0x80) index--;
    return index;
}

void popUtf8(std::string& text) {
    if (text.empty()) return;
    text.erase(utf8Start(text, text.size() - 1));
}

std::string toLower(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

}  // namespace inode
