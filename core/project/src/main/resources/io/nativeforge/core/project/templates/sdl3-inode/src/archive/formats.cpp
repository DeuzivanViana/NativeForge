#include "archive/formats.h"

#include <cerrno>
#include <cstring>

#include "base/utf8.h"
#include "codec/gzip.h"
#include "files/file.h"
#include "files/path.h"

namespace inode::archive {
namespace {

constexpr size_t kHeadSize = 512;

// What a format is recognized by: the beginning of the file, and more of it when that is not enough.
struct Candidate {
    const std::string& path;
    const files::File& file;
    std::string_view head;
    Progress& progress;

    bool startsWith(std::string_view magic) const { return head.substr(0, magic.size()) == magic; }
};

struct FormatReader {
    bool (*matches)(const Candidate&);
    ArchivePtr (*open)(const Candidate&, Status&);
};

bool isTar(std::string_view head) {
    return head.size() == kHeadSize && isTarHeader(reinterpret_cast<const uint8_t*>(head.data()));
}

bool isGzip(const Candidate& candidate) {
    return codec::isGzip(reinterpret_cast<const uint8_t*>(candidate.head.data()), candidate.head.size());
}

// Decompresses the first block and looks for a tar header in it.
bool isGzippedTar(const Candidate& candidate) {
    if (!isGzip(candidate)) return false;
    files::FileSource source(candidate.file, 0, candidate.file.size());
    codec::MemorySink first(kHeadSize);
    (void)codec::gunzip(source, first, &candidate.progress.cancelFlag());
    return isTar({reinterpret_cast<const char*>(first.bytes.data()), first.bytes.size()});
}

// Tried in this order.
constexpr FormatReader kReaders[] = {
    {[](const Candidate& c) { return c.startsWith("PK\x03\x04") || c.startsWith("PK\x05\x06"); },
     [](const Candidate& c, Status& status) { return openZip(c.path, status); }},
    {isGzippedTar, [](const Candidate& c, Status& status) { return openTar(c.path, true, c.progress, status); }},
    {isGzip, [](const Candidate& c, Status& status) { return openGzip(c.path, status); }},
    {[](const Candidate& c) { return isTar(c.head); },
     [](const Candidate& c, Status& status) { return openTar(c.path, false, c.progress, status); }},
};

// Known, but without a reader yet: naming them is a better answer than "not an archive".
constexpr struct {
    std::string_view magic, name;
} kUnsupported[] = {
    {"BZh", "bzip2"},
    {{"\xFD" "7zXZ\0", 6}, "xz"},
    {"\x28\xB5\x2F\xFD", "Zstandard"},
    {"7z\xBC\xAF\x27\x1C", "7-Zip"},
    {"Rar!\x1A\x07", "RAR"},
    {"\x04\x22\x4D\x18", "LZ4"},
};

}  // namespace

ArchivePtr open(const std::string& path, Progress& progress, Status& status) {
    files::File file = files::File::openRead(path, status);
    if (!file.isOpen()) return nullptr;
    char head[kHeadSize];
    const long count = file.readAt(0, head, sizeof head);
    if (count < 0) {
        status = Status::fromErrno("Read " + path, errno);
        return nullptr;
    }
    const Candidate candidate{path, file, {head, static_cast<size_t>(count)}, progress};
    for (const FormatReader& reader : kReaders) {
        if (reader.matches(candidate)) return reader.open(candidate, status);
    }
    for (const auto& known : kUnsupported) {
        if (candidate.startsWith(known.magic)) {
            status = Status::failure(std::string(known.name) + " is not supported yet: ZIP (APK, JAR...), tar, tar.gz and .gz are");
            return nullptr;
        }
    }
    // Self-extracting archives and some APK tools put data before the ZIP: the central
    // directory at the end still says where everything is.
    if (ArchivePtr zip = openZip(path, status)) return zip;
    status = Status::failure("Not an archive this app can open");
    return nullptr;
}

std::string folderNameFor(std::string_view archiveName) {
    const std::string lower = toLower(archiveName);
    for (const std::string_view suffix : {".tar.gz", ".tar"}) {
        if (lower.size() > suffix.size() && lower.ends_with(suffix)) return std::string(archiveName.substr(0, lower.size() - suffix.size()));
    }
    const size_t dot = archiveName.find_last_of('.');
    // Without an extension the folder would have the name of the file, which is taken.
    if (dot == std::string_view::npos || dot == 0) return std::string(archiveName) + " files";
    return std::string(archiveName.substr(0, dot));
}

}  // namespace inode::archive
