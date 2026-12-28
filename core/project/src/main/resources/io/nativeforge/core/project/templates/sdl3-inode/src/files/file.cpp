// 32-bit phones have files larger than 2 GB too: this makes off_t 64 bits wide everywhere.
#define _FILE_OFFSET_BITS 64

#include "files/file.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>

#include "files/path.h"

namespace inode::files {

File& File::operator=(File&& other) noexcept {
    if (this != &other) {
        if (fd_ >= 0) ::close(fd_);
        fd_ = other.release();
    }
    return *this;
}

File::~File() {
    if (fd_ >= 0) ::close(fd_);
}

File File::openRead(const std::string& path, Status& status) {
    int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    status = fd < 0 ? Status::fromErrno("Cannot open " + std::string(nameOf(path)), errno) : Status::success();
    return File(fd);
}

File File::create(const std::string& path, Status& status, mode_t mode) {
    int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, mode);
    status = fd < 0 ? Status::fromErrno("Cannot create " + std::string(nameOf(path)), errno) : Status::success();
    return File(fd);
}

long File::readAt(uint64_t offset, void* buffer, size_t size) const {
    size_t done = 0;
    while (done < size) {
        ssize_t count = ::pread(fd_, static_cast<char*>(buffer) + done, size - done, static_cast<off_t>(offset + done));
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) return -1;
        if (count == 0) break;
        done += static_cast<size_t>(count);
    }
    return static_cast<long>(done);
}

bool File::writeAll(const void* data, size_t size) {
    size_t done = 0;
    while (done < size) {
        ssize_t count = ::write(fd_, static_cast<const char*>(data) + done, size - done);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return false;
        done += static_cast<size_t>(count);
    }
    return true;
}

bool File::writeAt(uint64_t offset, const std::string& bytes) {
    return ::pwrite(fd_, bytes.data(), bytes.size(), static_cast<off_t>(offset)) == static_cast<ssize_t>(bytes.size());
}

bool File::truncate(uint64_t size) {
    return ::ftruncate(fd_, static_cast<off_t>(size)) == 0 && ::lseek(fd_, static_cast<off_t>(size), SEEK_SET) >= 0;
}

void File::setModified(int64_t unixSeconds) {
    timespec time{};
    time.tv_sec = static_cast<time_t>(unixSeconds);
    const timespec accessedAndModified[2] = {time, time};
    ::futimens(fd_, accessedAndModified);
}

uint64_t File::size() const {
    struct stat info;
    return ::fstat(fd_, &info) == 0 ? static_cast<uint64_t>(info.st_size) : 0;
}

long FileSource::read(uint8_t* buffer, size_t capacity) {
    size_t want = static_cast<size_t>(std::min<uint64_t>(capacity, left_));
    if (want == 0) return 0;
    long count = file_.readAt(offset_, buffer, want);
    if (count < 0) {
        error_ = std::string("Read error: ") + std::strerror(errno);
        return -1;
    }
    offset_ += static_cast<uint64_t>(count);
    left_ -= static_cast<uint64_t>(count);
    return count;
}

bool FileSink::write(const uint8_t* data, size_t size) {
    if (!file_.writeAll(data, size)) {
        error = errno;
        return false;
    }
    progress_.addBytes(size);
    return true;
}

}  // namespace inode::files
