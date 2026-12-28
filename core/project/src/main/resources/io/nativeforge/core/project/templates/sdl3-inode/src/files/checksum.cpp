#include "files/checksum.h"

#include "codec/digest.h"
#include "files/file.h"
#include "files/path.h"

namespace inode::files {
namespace {

constexpr size_t kPiece = 256 * 1024;

}  // namespace

Status checksums(const std::string& path, std::vector<Checksum>& out, Progress& progress) {
    Status status;
    const File file = File::openRead(path, status);
    if (!file.isOpen()) return status;
    progress.setTotals(file.size(), 0);
    progress.setCurrent(nameOf(path));

    const auto digests = codec::standardDigests();
    FileSource source(file, 0, UINT64_MAX);
    std::vector<uint8_t> piece(kPiece);
    for (;;) {
        if (progress.cancelled()) return Status::cancelled();
        const long count = source.read(piece.data(), piece.size());
        if (count < 0) return Status::failure(source.error());
        if (count == 0) break;
        for (const auto& digest : digests) digest->add(piece.data(), static_cast<size_t>(count));
        progress.addBytes(static_cast<uint64_t>(count));
    }
    out.clear();
    for (const auto& digest : digests) out.push_back({digest->name(), digest->finish()});
    return Status::success();
}

}  // namespace inode::files
