#pragma once

#include "archive/formats.h"
#include "browser/place.h"

namespace inode::browser {

// A folder inside an archive. The archive is read once and shared by all its folders.
class ArchivePlace final : public Place {
public:
    // `inner`: the folder inside the archive, "" for its root. `outside`: where it was opened from.
    ArchivePlace(archive::ArchivePtr archive, std::string inner, PlacePtr outside)
        : archive_(std::move(archive)), inner_(std::move(inner)), outside_(std::move(outside)) {}

    Kind kind() const override { return Kind::Archive; }
    std::string path() const override { return archive_->file() + "!/" + inner_; }
    std::string title() const override;
    Listing list(const ListOptions& options) const override;
    PlacePtr enter(const Row& row) const override;
    Exit parent() const override;
    std::string realPath(const Row&) const override { return {}; }
    Status unpack(const Row& row, const std::string& target, Progress& progress) const override;
    Status copyTo(const std::string& destination, const std::vector<Row>& rows, files::Conflict conflict, Progress& progress,
                  Report& report) const override;
    Facts describe(const Row& row) const override;

    const std::string& file() const { return archive_->file(); }
    Facts describeArchive() const;

private:
    Row rowOf(const archive::Entry& entry) const;

    archive::ArchivePtr archive_;
    std::string inner_;
    PlacePtr outside_;
};

}  // namespace inode::browser
