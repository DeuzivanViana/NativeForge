#include "browser/archive_place.h"

#include "archive/zip_layout.h"
#include "base/format.h"
#include "files/path.h"

namespace inode::browser {
namespace {

double percent(uint64_t part, uint64_t whole) { return 100.0 * static_cast<double>(part) / static_cast<double>(whole); }

std::string methodName(uint16_t method) {
    if (method == archive::zip::kStored) return "stored";
    if (method == archive::zip::kDeflated) return "deflate";
    return format("method %u", method);
}

std::string sizeWithBytes(uint64_t bytes) { return formatSize(bytes) + "  (" + formatCount(bytes) + " bytes)"; }

}  // namespace

std::string ArchivePlace::title() const {
    const std::string name(files::nameOf(file()));
    return inner_.empty() ? name : name + "!/" + std::string(files::nameOf(inner_));
}

Row ArchivePlace::rowOf(const archive::Entry& entry) const {
    Row row;
    row.name = entry.name();
    row.id = entry.path;
    row.directory = entry.directory;
    row.symlink = entry.symlink;
    row.size = entry.size;
    row.modified = entry.modified;
    row.kind = files::kindOf(row.name, row.directory);
    if (!row.directory && archive_->format() == archive::Format::Zip) {
        row.detail = methodName(entry.method);
        if (entry.size > 0) row.detail += format(" %3.0f%%", percent(entry.packedSize, entry.size));
        if (entry.encrypted) row.detail += " locked";
        row.detail += "  ";
    }
    // Many archives do not list their folders, which then have no time of their own.
    row.detail += entry.implicit ? "folder" : formatTime(entry.modified);
    return row;
}

Listing ArchivePlace::list(const ListOptions& options) const {
    Listing listing;
    for (const size_t index : archive_->children(inner_)) {
        const archive::Entry& entry = archive_->entries()[index];
        if (options.showHidden || entry.name()[0] != '.') listing.rows.push_back(rowOf(entry));
    }
    listing.summary = std::string(archive::formatName(archive_->format())) + "  " + formatSize(archive_->totalSize());
    return listing;
}

PlacePtr ArchivePlace::enter(const Row& row) const { return std::make_shared<ArchivePlace>(archive_, row.id, outside_); }

Place::Exit ArchivePlace::parent() const {
    if (inner_.empty()) return {outside_, std::string(files::nameOf(file()))};
    const size_t slash = inner_.find_last_of('/');
    const std::string above = slash == std::string::npos ? std::string() : inner_.substr(0, slash);
    return {std::make_shared<ArchivePlace>(archive_, above, outside_), std::string(files::nameOf(inner_))};
}

Status ArchivePlace::unpack(const Row& row, const std::string& target, Progress& progress) const {
    const archive::Entry* entry = archive_->find(row.id);
    if (entry == nullptr) return Status::failure(row.name + " is not in the archive");
    progress.setTotals(entry->size, 1);
    return archive_->extractFile(*entry, target, progress);
}

Status ArchivePlace::copyTo(const std::string& destination, const std::vector<Row>& rows, files::Conflict conflict, Progress& progress,
                            Report& report) const {
    std::vector<size_t> chosen;
    for (const Row& row : rows) {
        if (const archive::Entry* entry = archive_->find(row.id)) chosen.push_back(static_cast<size_t>(entry - archive_->entries().data()));
    }
    return archive_->extract(chosen, inner_, destination, conflict, progress, report);
}

Facts ArchivePlace::describe(const Row& row) const {
    const archive::Entry* entry = archive_->find(row.id);
    if (entry == nullptr) return {};
    Facts facts = {{"Name", row.name}, {"Inside", path()}};
    if (entry->directory) {
        facts.push_back({"Type", entry->implicit ? "Folder (implied by the paths inside)" : "Folder"});
    } else {
        facts.push_back({"Type", files::kindName(row.kind)});
        facts.push_back({"Size", sizeWithBytes(entry->size)});
        facts.push_back({"Stored", sizeWithBytes(entry->packedSize)});
        if (entry->size > 0 && archive_->format() == archive::Format::Zip) {
            facts.push_back({"Ratio", format("%.1f%% of the original", percent(entry->packedSize, entry->size))});
            facts.push_back({"Method", methodName(entry->method) + format(" (%u)", entry->method)});
            facts.push_back({"CRC-32", format("%08X", entry->crc)});
            facts.push_back({"Offset", format("0x%llX", static_cast<unsigned long long>(entry->offset))});
        }
    }
    if (entry->symlink) facts.push_back({"Link to", entry->linkTarget.empty() ? "(stored in the data)" : entry->linkTarget});
    if (entry->mode != 0) facts.push_back({"Mode", formatOctal(entry->mode)});
    if (entry->encrypted) facts.push_back({"Encrypted", "yes (cannot be read here)"});
    facts.push_back({"Modified", formatTime(entry->modified)});
    return facts;
}

Facts ArchivePlace::describeArchive() const {
    size_t fileCount = 0, folderCount = 0;
    for (const archive::Entry& entry : archive_->entries()) (entry.directory ? folderCount : fileCount)++;
    Facts facts = {
        {"File", file()},
        {"Format", archive::formatName(archive_->format())},
        {"Entries", formatCount(fileCount) + " files, " + formatCount(folderCount) + " folders"},
        {"Size", formatSize(archive_->totalSize())},
    };
    if (archive_->format() == archive::Format::Zip && archive_->totalSize() > 0) {
        facts.push_back({"Compressed", formatSize(archive_->totalPacked()) + format("  (%.1f%%)", percent(archive_->totalPacked(), archive_->totalSize()))});
    }
    for (const std::string& note : archive_->notes()) facts.push_back({"Note", note});
    return facts;
}

}  // namespace inode::browser
