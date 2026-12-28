#include <sys/stat.h>

#include "archive/archive.h"
#include "archive/formats.h"
#include "base/utf8.h"
#include "codec/gzip.h"
#include "files/file.h"
#include "files/path.h"

namespace inode::archive {
namespace {

// A single compressed file: one entry, named after the original file.
class GzipArchive final : public Archive {
public:
    explicit GzipArchive(const std::string& path) : Archive(Format::Gzip, path) {}

    Status load() {
        Status status;
        files::File file = files::File::openRead(this->file(), status);
        if (!file.isOpen()) return status;
        // Decode only the header: a sink that takes nothing stops at the first byte of data.
        codec::GzipHeader header;
        codec::MemorySink nothing(0);
        files::FileSource source(file, 0, file.size());
        status = codec::gunzip(source, nothing, nullptr, &header);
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

    Status read(const Entry&, codec::Sink& sink, Progress& progress) const override {
        Status status;
        files::File file = files::File::openRead(this->file(), status);
        if (!file.isOpen()) return status;
        files::FileSource source(file, 0, file.size());
        return codec::gunzip(source, sink, &progress.cancelFlag());
    }
};

}  // namespace

std::shared_ptr<const Archive> openGzip(const std::string& path, Status& status) {
    auto gzip = std::make_shared<GzipArchive>(path);
    status = gzip->load();
    if (!status.ok()) return nullptr;
    return gzip;
}

}  // namespace inode::archive
