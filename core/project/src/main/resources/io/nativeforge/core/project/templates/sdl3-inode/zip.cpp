// ZIP files, as described in PKWARE's APPNOTE.TXT: APK, AAB, JAR, AAR, EPUB, DOCX and friends are
// all ZIP files with agreed names inside.
//
// The end of a ZIP holds the "end of central directory" record, which points at the central
// directory: one header per entry with its name, sizes, CRC-32 and where its local header is.
// Reading only the central directory lists even a 2 GB APK instantly. ZIP64 extends the
// 32-bit fields for archives over 4 GB or with more than 65535 entries.
//
// Android packages add an "APK Signing Block" between the entries and the central directory
// (signature schemes v2 and later); it is reported in the archive notes.
#include <sys/stat.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <ctime>

#include "archive.h"
#include "fileops.h"

namespace inode::archive {
namespace {

uint16_t le16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | p[1] << 8); }
uint32_t le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 |
           static_cast<uint32_t>(p[3]) << 24;
}
uint64_t le64(const uint8_t* p) { return le32(p) | static_cast<uint64_t>(le32(p + 4)) << 32; }

constexpr uint32_t kLocalHeader = 0x04034B50;
constexpr uint32_t kCentralHeader = 0x02014B50;
constexpr uint32_t kEndOfDirectory = 0x06054B50;
constexpr uint32_t kZip64Locator = 0x07064B50;
constexpr uint32_t kZip64End = 0x06064B50;

// MS-DOS date and time (local time, two-second steps) to Unix time.
int64_t dosTime(uint16_t date, uint16_t time) {
    if (date == 0) return 0;
    struct tm t {};
    t.tm_year = ((date >> 9) & 0x7F) + 80;
    t.tm_mon = ((date >> 5) & 0x0F) - 1;
    t.tm_mday = date & 0x1F;
    t.tm_hour = (time >> 11) & 0x1F;
    t.tm_min = (time >> 5) & 0x3F;
    t.tm_sec = (time & 0x1F) * 2;
    t.tm_isdst = -1;
    return static_cast<int64_t>(std::mktime(&t));
}

const char* methodName(uint16_t method) {
    switch (method) {
        case 0: return "stored";
        case 8: return "deflate";
        case 9: return "deflate64";
        case 12: return "bzip2";
        case 14: return "LZMA";
        case 93: return "Zstandard";
        case 95: return "xz";
        case 99: return "AES encryption";
        default: return "unknown";
    }
}

// Names of the blocks Android puts in the APK Signing Block.
const char* signingBlockName(uint32_t id) {
    switch (id) {
        case 0x7109871A: return "v2 signature";
        case 0xF05368C0: return "v3 signature";
        case 0x1B93AD61: return "v3.1 signature";
        case 0x6DFF800D: return "source stamp";
        case 0x2146444E: return "Play metadata";
        case 0x42726577: return nullptr;  // padding
        default: return "unknown block";
    }
}

class ZipArchive final : public Archive {
public:
    explicit ZipArchive(const std::string& path) : Archive(Format::Zip, path) {}

    Status load() {
        Status status;
        files::File file = files::File::openRead(this->file(), status);
        if (!file.isOpen()) return status;
        uint64_t size = file.size();
        if (size < 22) return Status::failure("Too short to be a ZIP file");

        // The end record is the last 22 bytes plus a comment of up to 65535 bytes: search back.
        size_t tailSize = static_cast<size_t>(std::min<uint64_t>(size, 65535 + 22));
        std::vector<uint8_t> tail(tailSize);
        if (file.readAt(size - tailSize, tail.data(), tailSize) != static_cast<long>(tailSize)) {
            return Status::fromErrno("Read " + this->file(), errno);
        }
        long end = -1;
        for (long i = static_cast<long>(tailSize) - 22; i >= 0; i--) {
            if (le32(&tail[static_cast<size_t>(i)]) == kEndOfDirectory) {
                end = i;
                break;
            }
        }
        if (end < 0) return Status::failure("No ZIP central directory (not a ZIP, or cut short)");
        const uint8_t* record = &tail[static_cast<size_t>(end)];
        uint64_t endOffset = size - tailSize + static_cast<uint64_t>(end);
        uint64_t count = le16(record + 10);
        uint64_t directorySize = le32(record + 12);
        uint64_t directoryOffset = le32(record + 16);
        uint64_t directoryEnd = endOffset;  // where the central directory should end

        // ZIP64: a locator right before the end record points at a bigger end record.
        if (endOffset >= 20) {
            uint8_t locator[20];
            if (file.readAt(endOffset - 20, locator, 20) == 20 && le32(locator) == kZip64Locator) {
                uint64_t zip64Offset = le64(locator + 8);
                uint8_t zip64[56];
                if (file.readAt(zip64Offset, zip64, 56) == 56 && le32(zip64) == kZip64End) {
                    count = le64(zip64 + 32);
                    directorySize = le64(zip64 + 40);
                    directoryOffset = le64(zip64 + 48);
                    directoryEnd = zip64Offset;
                    notes_.push_back("ZIP64");
                }
            }
        }
        // Data in front of the ZIP (self-extracting archives) shifts every offset.
        if (directorySize > directoryEnd) return Status::failure("Corrupt ZIP: the central directory is larger than the file");
        uint64_t shift = directoryEnd - directorySize - std::min(directoryOffset, directoryEnd - directorySize);
        directoryOffset += shift;
        if (shift > 0) notes_.push_back(inode::format("%s of data before the ZIP", formatSize(shift).c_str()));

        readSigningBlock(file, directoryOffset);

        std::vector<uint8_t> directory(static_cast<size_t>(directorySize));
        if (file.readAt(directoryOffset, directory.data(), directory.size()) != static_cast<long>(directory.size())) {
            return Status::failure("Corrupt ZIP: the central directory is cut short");
        }
        entries_.reserve(static_cast<size_t>(std::min<uint64_t>(count, directorySize / 46)));
        size_t encrypted = 0, unsupported = 0;
        for (size_t at = 0; at + 46 <= directory.size() && le32(&directory[at]) == kCentralHeader;) {
            const uint8_t* h = &directory[at];
            size_t nameLength = le16(h + 28), extraLength = le16(h + 30), commentLength = le16(h + 32);
            size_t next = at + 46 + nameLength + extraLength + commentLength;
            if (next > directory.size()) return Status::failure("Corrupt ZIP: an entry runs past the central directory");
            Entry entry;
            uint16_t madeBy = le16(h + 4), flags = le16(h + 8);
            entry.method = le16(h + 10);
            entry.modified = dosTime(le16(h + 14), le16(h + 12));
            entry.crc = le32(h + 16);
            entry.packedSize = le32(h + 20);
            entry.size = le32(h + 24);
            entry.offset = le32(h + 42);
            entry.encrypted = (flags & 1) != 0 || entry.method == 99;
            std::string_view rawName(reinterpret_cast<const char*>(h + 46), nameLength);
            // Bit 11 says UTF-8. Without it the name is code page 437, but most tools write UTF-8 anyway.
            entry.path = (flags & 0x800) || isValidUtf8(rawName) ? std::string(rawName) : cp437ToUtf8(rawName);
            readExtra(h + 46 + nameLength, extraLength, rawName, entry, le32(h + 20) == 0xFFFFFFFF,
                      le32(h + 24) == 0xFFFFFFFF, le32(h + 42) == 0xFFFFFFFF);
            entry.offset += shift;
            uint32_t external = le32(h + 38);
            entry.directory = !rawName.empty() && (rawName.back() == '/' || rawName.back() == '\\');
            if ((madeBy >> 8) == 3) {  // made on Unix: the high 16 bits are st_mode
                uint32_t mode = external >> 16;
                entry.mode = mode & 07777;
                if (S_ISDIR(mode)) entry.directory = true;
                if (S_ISLNK(mode)) entry.symlink = true;
            } else if (external & 0x10) {  // MS-DOS directory attribute
                entry.directory = true;
            }
            if (entry.encrypted) encrypted++;
            if (!entry.directory && entry.method != 0 && entry.method != 8) unsupported++;
            entries_.push_back(std::move(entry));
            at = next;
        }
        if (encrypted > 0) notes_.push_back(inode::format("%zu encrypted entries (not supported)", encrypted));
        if (unsupported > 0) notes_.push_back(inode::format("%zu entries use a compression this app cannot read", unsupported));
        finish();
        return Status::success();
    }

    Status read(const Entry& entry, deflate::Sink& sink, Progress& progress) const override {
        if (entry.directory) return Status::failure("A folder has no contents to read");
        if (entry.encrypted) return Status::failure(std::string(entry.name()) + " is encrypted");
        if (entry.method != 0 && entry.method != 8) {
            return Status::failure(inode::format("%s uses %s compression (method %u), which this app cannot read",
                                          std::string(entry.name()).c_str(), methodName(entry.method), entry.method));
        }
        Status status;
        files::File file = files::File::openRead(this->file(), status);
        if (!file.isOpen()) return status;
        uint8_t local[30];
        if (file.readAt(entry.offset, local, 30) != 30 || le32(local) != kLocalHeader) {
            return Status::failure("Corrupt ZIP: no local header for " + entry.path);
        }
        uint64_t data = entry.offset + 30 + le16(local + 26) + le16(local + 28);
        files::FileSource source(file, data, entry.packedSize);
        CrcSink checked(sink);
        bool stopped = false;
        if (entry.method == 0) {
            status = copy(source, checked, progress, stopped);
        } else {
            deflate::BitReader bits(source);
            status = deflate::inflate(bits, checked, &progress.cancelFlag(), &stopped);
        }
        if (!status.ok() || stopped) return status;
        if (checked.length != entry.size) return Status::failure("Size mismatch in " + entry.path + ": the archive is damaged");
        if (checked.crc != entry.crc) return Status::failure("CRC-32 mismatch in " + entry.path + ": the archive is damaged");
        return Status::success();
    }

private:
    class CrcSink : public deflate::Sink {
    public:
        explicit CrcSink(deflate::Sink& next) : next_(next) {}
        bool write(const uint8_t* data, size_t size) override {
            crc = deflate::crc32(crc, data, size);
            length += size;
            return next_.write(data, size);
        }
        uint32_t crc = 0;
        uint64_t length = 0;

    private:
        deflate::Sink& next_;
    };

    static Status copy(deflate::Source& source, deflate::Sink& sink, Progress& progress, bool& stopped) {
        uint8_t buffer[65536];
        for (;;) {
            if (progress.cancelled()) return Status::cancelled();
            long count = source.read(buffer, sizeof buffer);
            if (count < 0) return Status::failure(source.error());
            if (count == 0) return Status::success();
            if (!sink.write(buffer, static_cast<size_t>(count))) {
                stopped = true;
                return Status::success();
            }
        }
    }

    // Extra fields: ZIP64 sizes (0x0001), Unix time (0x5455) and the Info-ZIP UTF-8 name (0x7075).
    static void readExtra(const uint8_t* extra, size_t length, std::string_view rawName, Entry& entry, bool bigPacked,
                          bool bigSize, bool bigOffset) {
        for (size_t at = 0; at + 4 <= length;) {
            uint16_t id = le16(extra + at), size = le16(extra + at + 2);
            const uint8_t* data = extra + at + 4;
            if (at + 4 + size > length) break;
            if (id == 0x0001) {
                // Only the fields that were 0xFFFFFFFF in the header are here, in this order.
                size_t field = 0;
                auto next = [&](bool present, uint64_t& value) {
                    if (!present || field + 8 > size) return;
                    value = le64(data + field);
                    field += 8;
                };
                next(bigSize, entry.size);
                next(bigPacked, entry.packedSize);
                next(bigOffset, entry.offset);
            } else if (id == 0x5455 && size >= 5 && (data[0] & 1)) {
                entry.modified = static_cast<int32_t>(le32(data + 1));
            } else if (id == 0x7075 && size > 5 && data[0] == 1) {
                if (le32(data + 1) == deflate::crc32(0, rawName.data(), rawName.size())) {
                    std::string_view name(reinterpret_cast<const char*>(data + 5), size - 5u);
                    if (isValidUtf8(name)) entry.path = std::string(name);
                }
            }
            at += 4 + size;
        }
    }

    // The APK Signing Block ends with its size and the magic "APK Sig Block 42" right before
    // the central directory; it is a list of (length, id, value) pairs.
    void readSigningBlock(const files::File& file, uint64_t directoryOffset) {
        if (directoryOffset < 32) return;
        uint8_t footer[24];
        if (file.readAt(directoryOffset - 24, footer, 24) != 24 || std::memcmp(footer + 8, "APK Sig Block 42", 16) != 0) return;
        uint64_t blockSize = le64(footer);
        if (blockSize < 24 || blockSize > directoryOffset - 8 || blockSize > (64u << 20)) return;
        std::vector<uint8_t> block(static_cast<size_t>(blockSize - 24));
        uint64_t pairs = directoryOffset - blockSize;  // after the block's leading size field
        if (file.readAt(pairs, block.data(), block.size()) != static_cast<long>(block.size())) return;
        std::string names;
        for (size_t at = 0; at + 12 <= block.size();) {
            uint64_t length = le64(&block[at]);
            if (length < 4 || length > block.size() - at - 8) break;
            if (const char* name = signingBlockName(le32(&block[at + 8]))) {
                if (!names.empty()) names += ", ";
                names += name;
            }
            at += 8 + static_cast<size_t>(length);
        }
        notes_.push_back("APK Signing Block (" + formatSize(blockSize + 8) + ")" + (names.empty() ? "" : ": " + names));
    }
};

}  // namespace

std::shared_ptr<const Archive> openZip(const std::string& path, Status& status) {
    auto zip = std::make_shared<ZipArchive>(path);
    status = zip->load();
    if (!status.ok()) return nullptr;
    return zip;
}

}  // namespace inode::archive
