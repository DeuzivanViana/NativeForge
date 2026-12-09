// Inode: an expert file manager for Android, written in C++20 on SDL3.
//
// Files (headers in include/, code in src/):
//   common.h    / common.cpp    Status, Progress, formatting helpers shared by every part
//   inflate.h   / inflate.cpp   DEFLATE decoder (RFC 1951), gzip (RFC 1952) and CRC-32
//   archive.h   / archive.cpp   archives as folders: format detection, the entry tree, extraction
//                 zip.cpp       ZIP and ZIP64 (APK, JAR, AAR, EPUB, DOCX...): central directory
//                 tar.cpp       tar (ustar, GNU, pax), tar.gz and plain .gz
//   fileops.h   / fileops.cpp   folders and files: list, sort, copy, move, delete, rename, kinds
//   jobs.h      / jobs.cpp      long operations on a worker thread, with progress and cancel
//   platform.h  / platform.cpp  Android through JNI: storage access, places, "Open with", share
//   ui.h        / ui.cpp        theme, fonts and text cache, drawing helpers, touch gestures
//   app.h       / app.cpp       the two panels, the toolbar and what each action does
//                 dialogs.cpp   menus, confirmations, text input, progress, properties
//                 viewers.cpp   image viewer, text viewer and hex viewer
//                 main.cpp      SDL setup and the event loop
//
// Everything below ui.h is plain C++ and POSIX without SDL, so the file and archive code also
// builds into command line tools or unit tests on a computer.
#pragma once

#include <atomic>
#include <cstdint>
#include <ctime>
#include <mutex>
#include <string>
#include <string_view>

namespace inode {

// The outcome of an operation: success, or a message that says what failed and why.
class [[nodiscard]] Status {
public:
    static Status success() { return {}; }
    static Status failure(std::string message);
    // "<what>: <strerror(error)>", the way command line tools report errors.
    static Status fromErrno(std::string_view what, int error);
    static Status cancelled();

    bool ok() const { return !failed_; }
    bool wasCancelled() const { return cancelled_; }
    const std::string& message() const { return message_; }

private:
    bool failed_ = false;
    bool cancelled_ = false;
    std::string message_;
};

// What to do when a file being copied, moved or extracted already exists at the destination.
enum class Conflict { Overwrite, Skip, KeepBoth };

// Shared between a worker thread (which updates it) and the UI (which reads it every frame).
class Progress {
public:
    struct Snapshot {
        uint64_t bytes = 0, totalBytes = 0;
        uint64_t items = 0, totalItems = 0;
        std::string current;  // the file being worked on
    };

    void setTotals(uint64_t bytes, uint64_t items);
    // Starts counting again from zero (a second phase of the same job); keeps a Cancel.
    void restart();
    void addBytes(uint64_t count) { bytes_.fetch_add(count, std::memory_order_relaxed); }
    void addItem() { items_.fetch_add(1, std::memory_order_relaxed); }
    void setCurrent(std::string_view name);

    void cancel() { cancelled_.store(true); }
    bool cancelled() const { return cancelled_.load(std::memory_order_relaxed); }
    const std::atomic<bool>& cancelFlag() const { return cancelled_; }

    Snapshot snapshot() const;

private:
    std::atomic<uint64_t> bytes_{0}, totalBytes_{0}, items_{0}, totalItems_{0};
    std::atomic<bool> cancelled_{false};
    mutable std::mutex mutex_;
    std::string current_;
};

// What a copy, move, delete or extraction did, for the message shown afterwards.
struct Report {
    uint64_t done = 0, skipped = 0, failed = 0, bytes = 0;
    std::string firstError;  // the first failure, when some items failed but the rest went on

    void fail(const Status& status);
};

// ---------------------------------------------------------------- formatting

std::string formatSize(uint64_t bytes);             // "1.4 MB", "512 B"
std::string formatCount(uint64_t value);            // "1,234,567"
std::string formatTime(int64_t unixSeconds);        // "2026-12-09 21:40", local time
std::string formatPermissions(uint32_t mode);       // "drwxr-x---", as ls -l
std::string formatOctal(uint32_t mode);             // "0750"
std::string formatDuration(double seconds);         // "0.8 s", "2 min 05 s"
// snprintf into a std::string.
std::string format(const char* pattern, ...) __attribute__((format(printf, 1, 2)));

// ---------------------------------------------------------------- UTF-8

bool isValidUtf8(std::string_view text);
// Bytes from old ZIP tools (code page 437) turned into UTF-8.
std::string cp437ToUtf8(std::string_view bytes);
// Index of the start of the UTF-8 character that contains byte `index`.
size_t utf8Start(std::string_view text, size_t index);
// Removes the last UTF-8 character (for Backspace).
void popUtf8(std::string& text);

std::string toLower(std::string_view text);

}  // namespace inode
