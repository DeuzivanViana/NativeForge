#pragma once

#include <sys/types.h>

#include <cstdint>
#include <string>

#include "base/progress.h"
#include "codec/stream.h"

namespace inode::files {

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
    // Replaces bytes written earlier, without moving the end that writeAll() continues from.
    bool writeAt(uint64_t offset, const std::string& bytes);
    // Cuts the file; writeAll() goes on from the new end.
    bool truncate(uint64_t size);
    // Best effort: some file systems keep no time.
    void setModified(int64_t unixSeconds);
    uint64_t size() const;

private:
    int fd_ = -1;
};

// Reads a range of a file, for decoders.
class FileSource : public codec::Source {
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
class FileSink : public codec::Sink {
public:
    FileSink(File& file, Progress& progress) : file_(file), progress_(progress) {}
    bool write(const uint8_t* data, size_t size) override;
    int error = 0;  // errno of a failed write

private:
    File& file_;
    Progress& progress_;
};

}  // namespace inode::files
