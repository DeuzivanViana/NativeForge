#include "archive/zip_writer.h"

#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <ctime>

#include "archive/zip_layout.h"
#include "codec/crc32.h"
#include "codec/deflate.h"
#include "files/file.h"
#include "files/kind.h"
#include "files/operations.h"
#include "files/path.h"

namespace inode::archive {
namespace {

using namespace zip;

constexpr uint16_t kVersionDeflate = 20, kVersionZip64 = 45;
constexpr uint16_t kMadeOnUnix = 3 << 8 | kVersionZip64;
constexpr uint64_t kMostEntries = 0xFFFF;
constexpr size_t kLongestName = 0xFFFF;
// From this size on the local header has room for 64-bit sizes: compressed data can end up slightly larger.
constexpr uint64_t kZip64From = 0xF0000000;

struct Record {
    std::string name;
    uint16_t method = kStored;
    uint32_t dosTime = 0, crc = 0, mode = 0;
    uint64_t size = 0, packed = 0, offset = 0;
    bool zip64Sizes = false;

    uint16_t version() const { return zip64Sizes || offset >= kTooBig ? kVersionZip64 : kVersionDeflate; }
};

// Unix time to MS-DOS date (high half) and time (low half), which begin in 1980.
uint32_t dosTimeOf(time_t when) {
    struct tm t {};
    if (localtime_r(&when, &t) == nullptr || t.tm_year < 80) return 1u << 21 | 1u << 16;
    return static_cast<uint32_t>((t.tm_year - 80) << 25 | (t.tm_mon + 1) << 21 | t.tm_mday << 16 | t.tm_hour << 11 | t.tm_min << 5 | t.tm_sec / 2);
}

// Compressing these again takes time and saves nothing.
bool isCompressedAlready(std::string_view name) {
    switch (files::kindOf(name, false)) {
        case files::Kind::Archive:
        case files::Kind::Package:
        case files::Kind::Audio:
        case files::Kind::Video: return true;
        case files::Kind::Image: {
            const std::string extension = files::extensionOf(name);
            return extension != "bmp" && extension != "svg" && extension != "tga";
        }
        default: return false;
    }
}

std::string localHeader(const Record& record) {
    std::string out;
    put32(out, kLocalHeader);
    put16(out, record.version());
    put16(out, kUtf8Names);
    put16(out, record.method);
    put32(out, record.dosTime);
    put32(out, record.crc);
    put32(out, record.zip64Sizes ? kTooBig : record.packed);
    put32(out, record.zip64Sizes ? kTooBig : record.size);
    put16(out, record.name.size());
    put16(out, record.zip64Sizes ? 20 : 0);
    out += record.name;
    if (record.zip64Sizes) {
        put16(out, kZip64Extra);
        put16(out, 16);
        put64(out, record.size);
        put64(out, record.packed);
    }
    return out;
}

std::string centralHeader(const Record& record) {
    const bool farAway = record.offset >= kTooBig;
    std::string extra;
    if (record.zip64Sizes || farAway) {
        put16(extra, kZip64Extra);
        put16(extra, (record.zip64Sizes ? 16 : 0) + (farAway ? 8 : 0));
        if (record.zip64Sizes) {
            put64(extra, record.size);
            put64(extra, record.packed);
        }
        if (farAway) put64(extra, record.offset);
    }
    std::string out;
    put32(out, kCentralHeader);
    put16(out, kMadeOnUnix);
    put16(out, record.version());
    put16(out, kUtf8Names);
    put16(out, record.method);
    put32(out, record.dosTime);
    put32(out, record.crc);
    put32(out, record.zip64Sizes ? kTooBig : record.packed);
    put32(out, record.zip64Sizes ? kTooBig : record.size);
    put16(out, record.name.size());
    put16(out, extra.size());
    put16(out, 0);  // comment length
    put16(out, 0);  // disk number
    put16(out, 0);  // internal attributes
    put32(out, static_cast<uint64_t>(record.mode) << 16 | (S_ISDIR(record.mode) ? 0x10 : 0));
    put32(out, farAway ? kTooBig : record.offset);
    return out + record.name + extra;
}

std::string endOfDirectory(uint64_t count, uint64_t offset, uint64_t size) {
    std::string out;
    if (count >= kMostEntries || offset >= kTooBig || size >= kTooBig) {
        put32(out, kZip64End);
        put64(out, 44);  // the size of the rest of this record
        put16(out, kMadeOnUnix);
        put16(out, kVersionZip64);
        put32(out, 0);
        put32(out, 0);
        put64(out, count);
        put64(out, count);
        put64(out, size);
        put64(out, offset);
        put32(out, kZip64Locator);
        put32(out, 0);
        put64(out, offset + size);
        put32(out, 1);
    }
    put32(out, kEndOfDirectory);
    put16(out, 0);
    put16(out, 0);
    put16(out, std::min(count, kMostEntries));
    put16(out, std::min(count, kMostEntries));
    put32(out, std::min<uint64_t>(size, kTooBig));
    put32(out, std::min<uint64_t>(offset, kTooBig));
    put16(out, 0);
    return out;
}

// Reads a file for the archive, noting its size and CRC-32 on the way.
class CheckedSource : public codec::Source {
public:
    CheckedSource(const files::File& file, Progress& progress) : source_(file, 0, UINT64_MAX), progress_(progress) {}

    long read(uint8_t* buffer, size_t capacity) override {
        const long count = source_.read(buffer, capacity);
        if (count > 0) {
            crc = codec::crc32(crc, buffer, static_cast<size_t>(count));
            size += static_cast<uint64_t>(count);
            progress_.addBytes(static_cast<uint64_t>(count));
        }
        return count;
    }
    std::string error() const override { return source_.error(); }

    uint32_t crc = 0;
    uint64_t size = 0;

private:
    files::FileSource source_;
    Progress& progress_;
};

class OutputSink : public codec::Sink {
public:
    explicit OutputSink(files::File& file) : file_(file) {}
    bool write(const uint8_t* data, size_t size) override {
        if (!file_.writeAll(data, size)) {
            error = errno;
            return false;
        }
        written += size;
        return true;
    }
    uint64_t written = 0;
    int error = 0;

private:
    files::File& file_;
};

class ZipWriter {
public:
    ZipWriter(files::File& out, const struct stat& self, Progress& progress, Report& report)
        : out_(out), self_(self), progress_(progress), report_(report) {}

    // Only a problem with the archive itself, or a cancel, is returned; a source that fails goes to the report.
    Status add(const std::string& path, const std::string& name) {
        if (progress_.cancelled()) return Status::cancelled();
        struct stat info;
        if (::lstat(path.c_str(), &info) != 0) {
            report_.fail(Status::fromErrno(name, errno));
            return Status::success();
        }
        progress_.setCurrent(files::nameOf(path));
        const bool isThisArchive = info.st_ino == self_.st_ino && info.st_dev == self_.st_dev;
        if (isThisArchive) return Status::success();
        if (S_ISDIR(info.st_mode)) return addFolder(path, name, info);
        if (S_ISREG(info.st_mode)) return addFile(path, name, info);
        report_.skipped++;
        return Status::success();
    }

    Status finish() {
        std::string directory;
        for (const Record& record : records_) directory += centralHeader(record);
        const uint64_t start = position_;
        return write(directory + endOfDirectory(records_.size(), start, directory.size()));
    }

private:
    Status addFolder(const std::string& path, const std::string& name, const struct stat& info) {
        Record record = recordFor(name + "/", info);
        if (Status status = write(localHeader(record)); !status.ok()) return status;
        keep(std::move(record));
        Status failure = Status::success();
        const Status status = files::forEachChild(path, [&](const std::string& child) {
            failure = add(child, name + "/" + std::string(files::nameOf(child)));
            return failure;
        });
        if (failure.ok() && !status.ok()) report_.fail(status);  // the folder could not be read
        return failure;
    }

    Status addFile(const std::string& path, const std::string& name, const struct stat& info) {
        Status opened;
        const files::File in = files::File::openRead(path, opened);
        if (!in.isOpen() || name.size() > kLongestName) {
            report_.fail(in.isOpen() ? Status::failure(name + ": the path is too long for a ZIP") : opened);
            return Status::success();
        }
        Record record = recordFor(name, info);
        record.method = isCompressedAlready(name) ? kStored : kDeflated;
        record.zip64Sizes = static_cast<uint64_t>(info.st_size) >= kZip64From;
        // Sizes and CRC are not known yet: the header is written now to take its place, and again at the end.
        const uint64_t headerSize = localHeader(record).size();
        if (Status status = write(localHeader(record)); !status.ok()) return status;

        CheckedSource source(in, progress_);
        OutputSink sink(out_);
        const Status packed = record.method == kStored ? store(source, sink) : codec::deflate(source, sink, &progress_.cancelFlag());
        if (packed.wasCancelled()) return packed;
        if (sink.error != 0) return Status::fromErrno("Write the archive", sink.error);
        if (!packed.ok()) return rollBack(record.offset, Status::failure(name + ": " + packed.message()));
        record.crc = source.crc;
        record.size = source.size;
        record.packed = sink.written;
        if (!record.zip64Sizes && std::max(record.size, record.packed) >= kTooBig) {
            return rollBack(record.offset, Status::failure(name + ": the file grew while it was read"));
        }
        if (!out_.writeAt(record.offset, localHeader(record))) return Status::fromErrno("Write the archive", errno);
        position_ = record.offset + headerSize + record.packed;
        report_.bytes += record.size;
        keep(std::move(record));
        return Status::success();
    }

    Record recordFor(std::string name, const struct stat& info) const {
        Record record;
        record.name = std::move(name);
        record.mode = info.st_mode;
        record.dosTime = dosTimeOf(info.st_mtime);
        record.offset = position_;
        return record;
    }

    void keep(Record record) {
        records_.push_back(std::move(record));
        report_.done++;
        progress_.addItem();
    }

    // Takes back a file that could not be read to its end; the archive goes on without it.
    Status rollBack(uint64_t offset, const Status& why) {
        report_.fail(why);
        if (!out_.truncate(offset)) return Status::fromErrno("Write the archive", errno);
        position_ = offset;
        return Status::success();
    }

    Status store(codec::Source& source, codec::Sink& sink) {
        std::vector<uint8_t> buffer(1 << 16);
        for (;;) {
            if (progress_.cancelled()) return Status::cancelled();
            const long count = source.read(buffer.data(), buffer.size());
            if (count < 0) return Status::failure(source.error());
            if (count == 0 || !sink.write(buffer.data(), static_cast<size_t>(count))) return Status::success();
        }
    }

    Status write(const std::string& bytes) {
        if (!out_.writeAll(bytes.data(), bytes.size())) return Status::fromErrno("Write the archive", errno);
        position_ += bytes.size();
        return Status::success();
    }

    files::File& out_;
    const struct stat& self_;
    Progress& progress_;
    Report& report_;
    std::vector<Record> records_;
    uint64_t position_ = 0;
};

Status writeZip(const std::vector<std::string>& sources, files::File& out, Progress& progress, Report& report) {
    files::Totals totals;
    if (Status status = files::measure(sources, totals, progress); status.wasCancelled()) return status;
    progress.setTotals(totals.bytes, totals.files + totals.folders);
    struct stat self {};
    ::fstat(out.fd(), &self);
    ZipWriter writer(out, self, progress, report);
    for (const std::string& source : sources) {
        if (Status status = writer.add(source, std::string(files::nameOf(source))); !status.ok()) return status;
    }
    return writer.finish();
}

}  // namespace

Status createZip(const std::vector<std::string>& sources, const std::string& target, Progress& progress, Report& report) {
    const std::string part = target + ".part";
    Status status;
    files::File out = files::File::create(part, status);
    if (!out.isOpen()) return status;
    status = writeZip(sources, out, progress, report);
    if (status.ok() && ::rename(part.c_str(), target.c_str()) != 0) status = Status::fromErrno("Cannot create " + target, errno);
    if (!status.ok()) ::unlink(part.c_str());
    return status;
}

}  // namespace inode::archive
