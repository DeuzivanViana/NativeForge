// Folders and files with plain POSIX calls (opendir, lstat, open, rename, unlink...), which is
// what Android's storage is underneath. Long operations take a Progress so they can run on the
// worker thread (jobs.h), report how far they got and stop when cancelled.
#pragma once

#include <sys/types.h>

#include <string>
#include <string_view>
#include <vector>

#include "common.h"
#include "inflate.h"

namespace inode::files {

// ---------------------------------------------------------------- paths

std::string join(std::string_view folder, std::string_view name);
std::string parentOf(std::string_view path);    // "/a/b" -> "/a", "/a" -> "/"
std::string_view nameOf(std::string_view path);  // "/a/b.txt" -> "b.txt"
std::string extensionOf(std::string_view name);  // "b.TXT" -> "txt", "archive.tar.gz" -> "gz"
// True when `path` is `folder` itself or somewhere inside it.
bool isInside(std::string_view path, std::string_view folder);
// Rejects names a single file cannot have: empty, ".", "..", or containing '/' or NUL.
Status checkName(std::string_view name);
// "name (2).ext", the first such name that does not exist in `folder` yet.
std::string uniqueName(const std::string& folder, std::string_view name);

// ---------------------------------------------------------------- a folder's contents

struct Item {
    std::string name;
    bool directory = false;
    bool symlink = false;
    bool broken = false;  // a link whose target is gone
    uint64_t size = 0;
    int64_t modified = 0;
    uint32_t mode = 0;    // st_mode: type and permission bits
    uid_t owner = 0;
};

Status list(const std::string& folder, bool showHidden, std::vector<Item>& out);
Status stat(const std::string& path, Item& out);

enum class SortKey { Name, Size, Date, Type };
// Folders first, then by `key`; names compare "naturally" (file2 before file10), ignoring case.
void sort(std::vector<Item>& items, SortKey key, bool descending);
int naturalCompare(std::string_view a, std::string_view b);

// ---------------------------------------------------------------- what a file is

enum class Kind { Folder, Image, Text, Code, Archive, Package, Audio, Video, Document, Executable, Other };

Kind kindOf(std::string_view name, bool directory);
// The short label on a file's icon: its extension in capitals ("PNG", "APK"), or a dash.
std::string badgeOf(std::string_view name);
// A closer look at the first bytes, for files whose name says nothing (no or odd extension).
Kind sniff(const std::string& path);
const char* kindName(Kind kind);

// ---------------------------------------------------------------- changing things

Status makeFolder(const std::string& path);
Status makeFile(const std::string& path);
Status rename(const std::string& from, const std::string& to);

struct Totals {
    uint64_t bytes = 0, files = 0, folders = 0, links = 0;
};
// Adds up sizes below `paths` without following links.
Status measure(const std::vector<std::string>& paths, Totals& totals, Progress& progress);

// Names of `sources` that already exist in `destination`.
std::vector<std::string> conflicts(const std::vector<std::string>& sources, const std::string& destination);

Status copy(const std::vector<std::string>& sources, const std::string& destination, Conflict conflict,
            Progress& progress, Report& report);
// rename() when source and destination are on the same file system (instant), else copy and delete.
Status move(const std::vector<std::string>& sources, const std::string& destination, Conflict conflict,
            Progress& progress, Report& report);
Status remove(const std::vector<std::string>& paths, Progress& progress, Report& report);

struct Space {
    uint64_t total = 0, free = 0;
};
bool spaceOf(const std::string& path, Space& space);

// ---------------------------------------------------------------- files as streams

// An open file descriptor that closes itself.
class File {
public:
    File() = default;
    explicit File(int fd) : fd_(fd) {}
    File(File&& other) noexcept : fd_(other.release()) {}
    File& operator=(File&& other) noexcept;
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    ~File();

    static File openRead(const std::string& path, Status& status);
    // Creates or truncates; the file is created with `mode` (umask applies).
    static File create(const std::string& path, Status& status, mode_t mode = 0644);

    bool isOpen() const { return fd_ >= 0; }
    int fd() const { return fd_; }
    int release() {
        int fd = fd_;
        fd_ = -1;
        return fd;
    }
    // pread() until `size` bytes or the end of the file; -1 on error.
    long readAt(uint64_t offset, void* buffer, size_t size) const;
    bool writeAll(const void* data, size_t size);
    uint64_t size() const;

private:
    int fd_ = -1;
};

// Reads a range of a file, for decoders.
class FileSource : public deflate::Source {
public:
    FileSource(const File& file, uint64_t offset, uint64_t length) : file_(file), offset_(offset), left_(length) {}
    long read(uint8_t* buffer, size_t capacity) override;
    std::string error() const override { return error_; }

private:
    const File& file_;
    uint64_t offset_, left_;
    std::string error_ = "Read error";
};

// Writes into a file and counts bytes into a Progress.
class FileSink : public deflate::Sink {
public:
    FileSink(File& file, Progress& progress) : file_(file), progress_(progress) {}
    bool write(const uint8_t* data, size_t size) override;
    int error = 0;  // errno of a failed write

private:
    File& file_;
    Progress& progress_;
};

}  // namespace inode::files
