// tar archives (POSIX ustar, GNU and pax extensions), tar.gz and single .gz files.
//
// A tar is a sequence of 512-byte headers, each followed by the entry's data padded to 512
// bytes, and ends with zero blocks. There is no index: listing means walking every header.
// In a plain .tar the data between headers is skipped with a seek; in a .tar.gz everything has
// to be decompressed, so the scanner below takes the stream in pieces of any size.
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>

#include "archive.h"
#include "fileops.h"

namespace inode::archive {

namespace {

// A numeric header field: octal text, or base-256 (high bit set) for values that do not fit.
uint64_t number(const uint8_t* field, size_t length) {
    if (field[0] & 0x80) {
        if (field[0] == 0xFF) return 0;  // negative: not meaningful for sizes and times here
        uint64_t value = field[0] & 0x7F;
        for (size_t i = 1; i < length; i++) value = value << 8 | field[i];
        return value;
    }
    size_t i = 0;
    while (i < length && (field[i] == ' ' || field[i] == 0)) i++;
    uint64_t value = 0;
    for (; i < length && field[i] >= '0' && field[i] <= '7'; i++) value = value * 8 + (field[i] - '0');
    return value;
}

std::string text(const uint8_t* field, size_t length) {
    const void* end = std::memchr(field, 0, length);
    return std::string(reinterpret_cast<const char*>(field),
                       end ? static_cast<size_t>(static_cast<const uint8_t*>(end) - field) : length);
}

}  // namespace

bool isTarHeader(const uint8_t* block) {
    uint32_t sum = 0;
    int32_t signedSum = 0;
    for (int i = 0; i < 512; i++) {
        uint8_t c = (i >= 148 && i < 156) ? ' ' : block[i];
        sum += c;
        signedSum += static_cast<int8_t>(c);
    }
    bool digits = false;
    for (int i = 148; i < 156; i++) digits |= block[i] >= '0' && block[i] <= '7';
    uint64_t stored = number(block + 148, 8);
    // Very old tars summed signed chars.
    return digits && (stored == sum || static_cast<int64_t>(stored) == signedSum);
}

namespace {

// Walks a tar stream given in pieces, adding an Entry for each file, folder and link.
class TarScanner {
public:
    explicit TarScanner(std::vector<Entry>& out) : out_(out) {}

    Status feed(const uint8_t* data, size_t size) {
        size_t at = 0;
        while (at < size && state_ != State::End) {
            size_t n = 0;
            switch (state_) {
                case State::Header:
                    n = std::min(512 - fill_, size - at);
                    std::memcpy(header_ + fill_, data + at, n);
                    fill_ += n;
                    if (fill_ == 512) {
                        fill_ = 0;
                        position_ += n;
                        at += n;
                        Status status = header();
                        if (!status.ok()) return status;
                        continue;
                    }
                    break;
                case State::Data:
                    n = static_cast<size_t>(std::min<uint64_t>(remaining_, size - at));
                    if (meta_ != Meta::None && meta_ != Meta::Ignore) {
                        if (metadata_.size() + n > (1u << 20)) return Status::failure("Corrupt tar: oversized extended header");
                        metadata_.append(reinterpret_cast<const char*>(data + at), n);
                    }
                    break;
                case State::Padding:
                    n = static_cast<size_t>(std::min<uint64_t>(remaining_, size - at));
                    break;
                case State::End:
                    return Status::success();
            }
            at += n;
            position_ += n;
            if (state_ != State::Header) consumed(n);
        }
        return Status::success();
    }

    // Data that needs no reading: an entry's contents and the padding after them.
    uint64_t skippable() const {
        if (state_ == State::Padding) return remaining_;
        if (state_ == State::Data && meta_ == Meta::None) return remaining_;
        return 0;
    }
    void skip(uint64_t count) {
        position_ += count;
        consumed(count);
    }
    // How much to read next: the rest of a header, or of a metadata entry.
    size_t wanted() const {
        if (state_ == State::Header) return 512 - fill_;
        return static_cast<size_t>(std::min<uint64_t>(remaining_, 65536));
    }
    bool finished() const { return state_ == State::End; }
    uint64_t headers() const { return headers_; }
    uint64_t position() const { return position_; }

private:
    enum class State { Header, Data, Padding, End };
    enum class Meta { None, LongName, LongLink, Pax, Ignore };

    void consumed(uint64_t count) {
        remaining_ -= count;
        if (remaining_ > 0) return;
        if (state_ == State::Data) {
            endData();
        } else {
            state_ = State::Header;
        }
    }

    void startData(uint64_t size) {
        remaining_ = size;
        padding_ = (512 - size % 512) % 512;
        state_ = State::Data;
        if (size == 0) endData();
    }

    void endData() {
        switch (meta_) {
            case Meta::LongName: longName_ = metadata_.substr(0, metadata_.find('\0')); break;
            case Meta::LongLink: longLink_ = metadata_.substr(0, metadata_.find('\0')); break;
            case Meta::Pax: parsePax(); break;
            case Meta::None:
            case Meta::Ignore: break;
        }
        meta_ = Meta::None;
        metadata_.clear();
        remaining_ = padding_;
        state_ = padding_ > 0 ? State::Padding : State::Header;
    }

    // Records "<length> <key>=<value>\n"; the ones that matter here override the next header.
    void parsePax() {
        size_t at = 0;
        while (at < metadata_.size()) {
            size_t space = metadata_.find(' ', at);
            if (space == std::string::npos) break;
            size_t length = std::strtoul(metadata_.c_str() + at, nullptr, 10);
            if (length == 0 || at + length > metadata_.size()) break;
            std::string record = metadata_.substr(space + 1, at + length - space - 2);  // without the '\n'
            size_t equals = record.find('=');
            if (equals != std::string::npos) {
                std::string key = record.substr(0, equals), value = record.substr(equals + 1);
                if (key == "path") longName_ = value;
                else if (key == "linkpath") longLink_ = value;
                else if (key == "size") {
                    paxSize_ = std::strtoull(value.c_str(), nullptr, 10);
                    hasPaxSize_ = true;
                }
                else if (key == "mtime") paxTime_ = std::strtoll(value.c_str(), nullptr, 10);
            }
            at += length;
        }
    }

    Status header() {
        if (std::all_of(header_, header_ + 512, [](uint8_t b) { return b == 0; })) {
            state_ = State::End;  // the end-of-archive marker
            return Status::success();
        }
        if (!isTarHeader(header_)) {
            if (headers_ == 0) return Status::failure("Not a tar archive");
            return Status::failure(format("Corrupt tar header at offset %llu", static_cast<unsigned long long>(position_ - 512)));
        }
        headers_++;
        char type = static_cast<char>(header_[156]);
        uint64_t size = number(header_ + 124, 12);
        switch (type) {
            case 'L': meta_ = Meta::LongName; startData(size); return Status::success();
            case 'K': meta_ = Meta::LongLink; startData(size); return Status::success();
            case 'x': meta_ = Meta::Pax; startData(size); return Status::success();
            case 'g': case 'V': case 'M': meta_ = Meta::Ignore; startData(size); return Status::success();
            default: break;
        }

        Entry entry;
        bool posix = std::memcmp(header_ + 257, "ustar\0", 6) == 0;
        if (!longName_.empty()) {
            entry.path = longName_;
        } else {
            std::string prefix = posix ? text(header_ + 345, 155) : std::string();
            entry.path = prefix.empty() ? text(header_, 100) : prefix + "/" + text(header_, 100);
        }
        entry.mode = static_cast<uint32_t>(number(header_ + 100, 8) & 07777);
        entry.modified = paxTime_ != 0 ? paxTime_ : static_cast<int64_t>(number(header_ + 136, 12));
        if (hasPaxSize_) size = paxSize_;
        entry.offset = position_;
        bool keep = true;
        switch (type) {
            case '0': case '\0': case '7': entry.size = entry.packedSize = size; break;
            case '5': entry.directory = true; break;
            case '1': case '2':
                entry.symlink = true;
                entry.linkTarget = !longLink_.empty() ? longLink_ : text(header_ + 157, 100);
                break;
            default: keep = false; break;  // devices, FIFOs, GNU sparse files
        }
        if (keep) out_.push_back(std::move(entry));
        longName_.clear();
        longLink_.clear();
        paxTime_ = 0;
        hasPaxSize_ = false;
        meta_ = Meta::None;
        startData(size);
        return Status::success();
    }

    std::vector<Entry>& out_;
    State state_ = State::Header;
    Meta meta_ = Meta::None;
    uint8_t header_[512];
    size_t fill_ = 0;
    uint64_t remaining_ = 0, padding_ = 0, position_ = 0, headers_ = 0;
    std::string metadata_, longName_, longLink_;
    uint64_t paxSize_ = 0;
    bool hasPaxSize_ = false;
    int64_t paxTime_ = 0;
};

// Counts compressed bytes read, for the progress bar while a tar.gz is listed.
class CountingSource : public deflate::Source {
public:
    CountingSource(deflate::Source& next, Progress& progress) : next_(next), progress_(progress) {}
    long read(uint8_t* buffer, size_t capacity) override {
        long count = next_.read(buffer, capacity);
        if (count > 0) progress_.addBytes(static_cast<uint64_t>(count));
        return count;
    }
    std::string error() const override { return next_.error(); }

private:
    deflate::Source& next_;
    Progress& progress_;
};

// Passes on bytes [begin, begin + length) of a stream and stops once it has them all.
class SliceSink : public deflate::Sink {
public:
    SliceSink(uint64_t begin, uint64_t length, deflate::Sink& out) : begin_(begin), end_(begin + length), out_(out) {}
    bool write(const uint8_t* data, size_t size) override {
        uint64_t start = position_;
        position_ += size;
        uint64_t from = std::max(start, begin_), to = std::min(position_, end_);
        if (from < to && !out_.write(data + (from - start), static_cast<size_t>(to - from))) return false;
        return position_ < end_;
    }
    bool complete() const { return position_ >= end_; }

private:
    uint64_t begin_, end_, position_ = 0;
    deflate::Sink& out_;
};

class TarArchive final : public Archive {
public:
    TarArchive(const std::string& path, bool gzipped) : Archive(gzipped ? Format::TarGzip : Format::Tar, path) {}

    Status load(Progress& progress) {
        Status status;
        files::File file = files::File::openRead(this->file(), status);
        if (!file.isOpen()) return status;
        uint64_t size = file.size();
        progress.setTotals(size, 0);
        TarScanner scanner(entries_);
        if (format() == Format::Tar) {
            std::vector<uint8_t> buffer(65536);
            uint64_t offset = 0;
            while (offset < size && !scanner.finished()) {
                if (progress.cancelled()) return Status::cancelled();
                if (uint64_t skip = std::min(scanner.skippable(), size - offset)) {
                    scanner.skip(skip);  // file contents: seek past them
                    offset += skip;
                    progress.addBytes(skip);
                    continue;
                }
                long count = file.readAt(offset, buffer.data(), std::min(buffer.size(), scanner.wanted()));
                if (count < 0) return Status::fromErrno("Read " + this->file(), errno);
                if (count == 0) break;
                status = scanner.feed(buffer.data(), static_cast<size_t>(count));
                if (!status.ok()) return status;
                offset += static_cast<uint64_t>(count);
                progress.addBytes(static_cast<uint64_t>(count));
            }
        } else {
            class ScannerSink : public deflate::Sink {
            public:
                explicit ScannerSink(TarScanner& scanner) : scanner_(scanner) {}
                bool write(const uint8_t* data, size_t size) override {
                    status = scanner_.feed(data, size);
                    return status.ok() && !scanner_.finished();
                }
                Status status = Status::success();

            private:
                TarScanner& scanner_;
            } sink(scanner);
            files::FileSource fileSource(file, 0, size);
            CountingSource source(fileSource, progress);
            status = deflate::gunzip(source, sink, &progress.cancelFlag());
            if (status.wasCancelled()) return status;
            if (!sink.status.ok()) return sink.status;
            if (!status.ok()) {
                if (entries_.empty()) return status;
                notes_.push_back("Damaged: " + status.message() + "; the entries before it are listed");
            }
        }
        if (scanner.headers() == 0 && entries_.empty()) return Status::failure("Empty or not a tar archive");
        if (!scanner.finished()) notes_.push_back("No end-of-archive marker: the file may be cut short");
        finish();
        return Status::success();
    }

    Status read(const Entry& entry, deflate::Sink& sink, Progress& progress) const override {
        if (entry.directory || entry.symlink) return Status::failure("Not a regular file");
        Status status;
        files::File file = files::File::openRead(this->file(), status);
        if (!file.isOpen()) return status;
        if (format() == Format::Tar) {
            files::FileSource source(file, entry.offset, entry.size);
            uint8_t buffer[65536];
            uint64_t done = 0;
            while (done < entry.size) {
                if (progress.cancelled()) return Status::cancelled();
                long count = source.read(buffer, sizeof buffer);
                if (count < 0) return Status::failure(source.error());
                if (count == 0) return Status::failure("The tar file is cut short");
                done += static_cast<uint64_t>(count);
                if (!sink.write(buffer, static_cast<size_t>(count))) break;
            }
            return Status::success();
        }
        if (entry.size == 0) return Status::success();
        // tar.gz: decompress from the start up to the entry (gzip cannot seek).
        SliceSink slice(entry.offset, entry.size, sink);
        files::FileSource source(file, 0, file.size());
        status = deflate::gunzip(source, slice, &progress.cancelFlag());
        if (!status.ok()) return status;
        return slice.complete() ? Status::success() : Status::failure("The archive ends before " + entry.path);
    }

protected:
    // tar.gz: one pass over the stream writes every chosen file, instead of one pass per file.
    Status extractFiles(const std::vector<Target>& targets, Progress& progress, Report& report) const override {
        if (format() != Format::TarGzip) return Archive::extractFiles(targets, progress, report);
        std::vector<const Target*> pending;
        for (const auto& target : targets) {
            const Entry& entry = entries()[target.index];
            if (entry.size > 0) {
                pending.push_back(&target);
                continue;
            }
            Status status;  // empty files need no data
            files::File created = files::File::create(target.path, status);
            if (status.ok()) report.done++;
            else report.fail(status);
            progress.addItem();
        }
        if (pending.empty()) return Status::success();
        std::sort(pending.begin(), pending.end(), [this](const Target* a, const Target* b) {
            return entries()[a->index].offset < entries()[b->index].offset;
        });

        class Writer : public deflate::Sink {
        public:
            Writer(const TarArchive& archive, const std::vector<const Target*>& targets, Progress& progress, Report& report)
                : archive_(archive), targets_(targets), progress_(progress), report_(report) {}

            bool write(const uint8_t* data, size_t size) override {
                uint64_t start = position_;
                position_ += size;
                while (next_ < targets_.size()) {
                    if (progress_.cancelled()) return false;
                    const Target& target = *targets_[next_];
                    const Entry& entry = archive_.entries()[target.index];
                    uint64_t end = entry.offset + entry.size;
                    if (position_ <= entry.offset) return true;  // not there yet
                    if (!file_.isOpen() && !open(target, entry)) continue;
                    uint64_t from = std::max(start, entry.offset), to = std::min(position_, end);
                    if (from < to) {
                        if (!file_.writeAll(data + (from - start), static_cast<size_t>(to - from))) {
                            fail(target, Status::fromErrno("Write " + target.path, errno));
                            continue;
                        }
                        progress_.addBytes(to - from);
                    }
                    if (position_ < end) return true;  // the rest comes in the next piece
                    finishFile(entry);
                }
                return false;  // everything written: stop decompressing
            }

            // Removes a half-written file after an error or Cancel.
            void abandon() {
                if (file_.isOpen() && next_ < targets_.size()) {
                    file_ = files::File();
                    ::unlink(targets_[next_]->path.c_str());
                }
            }
            bool done() const { return next_ == targets_.size(); }

        private:
            bool open(const Target& target, const Entry& entry) {
                Status status;
                mode_t mode = entry.mode != 0 ? static_cast<mode_t>((entry.mode & 0777) | 0600) : 0644;
                file_ = files::File::create(target.path, status, mode);
                if (!file_.isOpen()) {
                    report_.fail(status);
                    progress_.addItem();
                    next_++;
                    return false;
                }
                progress_.setCurrent(entry.name());
                return true;
            }
            void fail(const Target& target, const Status& status) {
                file_ = files::File();
                ::unlink(target.path.c_str());
                report_.fail(status);
                progress_.addItem();
                next_++;
            }
            void finishFile(const Entry& entry) {
                if (entry.modified > 0) {
                    struct timespec times[2] = {{entry.modified, 0}, {entry.modified, 0}};
                    ::futimens(file_.fd(), times);
                }
                file_ = files::File();
                report_.done++;
                report_.bytes += entry.size;
                progress_.addItem();
                next_++;
            }

            const TarArchive& archive_;
            const std::vector<const Target*>& targets_;
            Progress& progress_;
            Report& report_;
            files::File file_;
            size_t next_ = 0;
            uint64_t position_ = 0;
        } writer(*this, pending, progress, report);

        Status status;
        files::File file = files::File::openRead(this->file(), status);
        if (!file.isOpen()) return status;
        files::FileSource source(file, 0, file.size());
        status = deflate::gunzip(source, writer, &progress.cancelFlag());
        if (progress.cancelled()) status = Status::cancelled();
        if (!status.ok() || !writer.done()) {
            writer.abandon();
            if (status.ok()) status = Status::failure("The archive ends before every file was extracted");
        }
        return status;
    }
};

// A single compressed file: one entry, named after the original file.
class GzipArchive final : public Archive {
public:
    explicit GzipArchive(const std::string& path) : Archive(Format::Gzip, path) {}

    Status load() {
        Status status;
        files::File file = files::File::openRead(this->file(), status);
        if (!file.isOpen()) return status;
        // Decode only the header: a sink that takes nothing stops at the first byte of data.
        deflate::GzipHeader header;
        deflate::MemorySink nothing(0);
        files::FileSource source(file, 0, file.size());
        status = deflate::gunzip(source, nothing, nullptr, &header);
        if (!status.ok()) return status;

        Entry entry;
        std::string name = std::string(files::nameOf(header.name));
        if (name.empty() || !files::checkName(name).ok()) {
            name = std::string(files::nameOf(this->file()));
            std::string lower = toLower(name);
            if (lower.size() > 3 && lower.compare(lower.size() - 3, 3, ".gz") == 0) name.resize(name.size() - 3);
            else if (lower.size() > 4 && lower.compare(lower.size() - 4, 4, ".tgz") == 0) name.replace(name.size() - 4, 4, ".tar");
            else name += ".out";
        }
        entry.path = name;
        entry.packedSize = file.size();
        // The trailer holds the size modulo 4 GB: exact below that.
        uint8_t trailer[4];
        if (file.size() >= 4 && file.readAt(file.size() - 4, trailer, 4) == 4) {
            entry.size = trailer[0] | trailer[1] << 8 | trailer[2] << 16 | static_cast<uint64_t>(trailer[3]) << 24;
        }
        struct stat info;
        entry.modified = header.modified != 0 ? header.modified : (::fstat(file.fd(), &info) == 0 ? info.st_mtime : 0);
        entries_.push_back(std::move(entry));
        finish();
        return Status::success();
    }

    Status read(const Entry&, deflate::Sink& sink, Progress& progress) const override {
        Status status;
        files::File file = files::File::openRead(this->file(), status);
        if (!file.isOpen()) return status;
        files::FileSource source(file, 0, file.size());
        return deflate::gunzip(source, sink, &progress.cancelFlag());
    }
};

}  // namespace

std::shared_ptr<const Archive> openTar(const std::string& path, bool gzipped, Progress& progress, Status& status) {
    auto tar = std::make_shared<TarArchive>(path, gzipped);
    status = tar->load(progress);
    if (!status.ok()) return nullptr;
    return tar;
}

std::shared_ptr<const Archive> openGzip(const std::string& path, Status& status) {
    auto gzip = std::make_shared<GzipArchive>(path);
    status = gzip->load();
    if (!status.ok()) return nullptr;
    return gzip;
}

}  // namespace inode::archive
