// Archives as read-only folders. A ZIP (and everything built on it: APK, JAR, AAR, AAB, XAPK,
// EPUB, DOCX...), a tar, a tar.gz or a single .gz file is opened once, its entries are read
// into a tree, and the panels browse that tree like a folder. Files come out with extract().
#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "common.h"
#include "inflate.h"

namespace inode::archive {

enum class Format { Zip, Tar, TarGzip, Gzip };
const char* formatName(Format format);

struct Entry {
    std::string path;         // "res/drawable/icon.png": '/' separated, no leading or trailing '/'
    bool directory = false;
    bool symlink = false;
    bool implicit = false;    // a folder that only exists as part of other entries' paths
    bool encrypted = false;   // ZIP entries protected with a password (not supported)
    uint64_t size = 0;        // uncompressed
    uint64_t packedSize = 0;  // as stored in the archive
    int64_t modified = 0;     // Unix time
    uint32_t mode = 0;        // Unix permission bits when the archive has them, else 0
    uint32_t crc = 0;         // ZIP: CRC-32 of the data
    uint16_t method = 0;      // ZIP: 0 stored, 8 deflate...
    uint64_t offset = 0;      // ZIP: local header offset; tar: data offset in the (uncompressed) stream
    std::string linkTarget;   // symbolic links

    std::string_view name() const;  // the last path component
};

class Archive {
public:
    virtual ~Archive() = default;

    Format format() const { return format_; }
    const std::string& file() const { return file_; }
    const std::vector<Entry>& entries() const { return entries_; }
    uint64_t totalSize() const { return totalSize_; }
    uint64_t totalPacked() const { return totalPacked_; }
    // A note about the archive, such as "APK signing block present" or "3 encrypted entries".
    const std::vector<std::string>& notes() const { return notes_; }

    // The direct children of folder `folder` ("" is the root), as indices into entries().
    const std::vector<size_t>& children(const std::string& folder) const;
    const Entry* find(const std::string& path) const;
    // The entry and, for a folder, everything below it.
    std::vector<size_t> collect(const std::string& path) const;

    // Writes the contents of a file entry into `sink`; checks the CRC where the format has one.
    virtual Status read(const Entry& entry, deflate::Sink& sink, Progress& progress) const = 0;

    // Extracts `which` (indices; folders bring their contents) into `destination`, keeping the
    // paths below `base` (the folder the panel shows). Names that would escape the destination
    // ("../x", absolute paths) never get this far (see cleanPath), and symbolic links are skipped.
    Status extract(const std::vector<size_t>& which, const std::string& base, const std::string& destination,
                   Conflict conflict, Progress& progress, Report& report) const;

    // Extracts one file entry to `target`, then sets its time and permissions.
    Status extractFile(const Entry& entry, const std::string& target, Progress& progress) const;

protected:
    Archive(Format format, std::string file) : format_(format), file_(std::move(file)) {}
    // Called by the readers once entries_ is filled: cleans paths, adds missing folders, indexes.
    void finish();

    // A file entry and the path it is extracted to.
    struct Target {
        size_t index;
        std::string path;
    };
    // Writes the planned files. One read() per file by default; a tar.gz overrides it to
    // decompress the stream once instead of once per file.
    virtual Status extractFiles(const std::vector<Target>& targets, Progress& progress, Report& report) const;

    std::vector<Entry> entries_;
    std::vector<std::string> notes_;

private:
    Format format_;
    std::string file_;
    uint64_t totalSize_ = 0, totalPacked_ = 0;
    std::unordered_map<std::string, std::vector<size_t>> children_;
    std::unordered_map<std::string, size_t> byPath_;
};

// Opens `path`, choosing the reader from the first bytes (not the name). Reading the entries of
// a large tar.gz means decompressing all of it, so progress is reported and can be cancelled.
std::shared_ptr<const Archive> open(const std::string& path, Progress& progress, Status& status);

// By name only, cheap enough for every row of a folder: .zip, .apk, .jar, .tar, .tgz, .gz...
bool isArchiveName(std::string_view name);
// By content: the first bytes of a file.
bool isArchiveData(const uint8_t* bytes, size_t size);

// Makes an entry path safe to browse and extract: '\' becomes '/', "./" and empty parts go,
// leading '/' goes. Returns false when the path climbs out with "..".
bool cleanPath(std::string& path);

// A 512-byte tar header with a valid checksum (tar.cpp).
bool isTarHeader(const uint8_t* block);

// Readers (zip.cpp, tar.cpp).
std::shared_ptr<const Archive> openZip(const std::string& path, Status& status);
std::shared_ptr<const Archive> openTar(const std::string& path, bool gzipped, Progress& progress, Status& status);
std::shared_ptr<const Archive> openGzip(const std::string& path, Status& status);

}  // namespace inode::archive
