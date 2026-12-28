#pragma once

#include "browser/place.h"
#include "files/recycle_bin.h"

namespace inode::browser {

// Everything in the recycle bin, newest first, under the names the files had.
class BinPlace final : public Place {
public:
    BinPlace(files::RecycleBin bin, PlacePtr from) : bin_(std::move(bin)), from_(std::move(from)) {}

    Kind kind() const override { return Kind::RecycleBin; }
    std::string path() const override { return "Recycle bin"; }
    std::string title() const override { return "Recycle bin"; }
    Listing list(const ListOptions& options) const override;
    // A thrown away folder has to be restored first: inside, its files would have lost their way back.
    PlacePtr enter(const Row&) const override { return nullptr; }
    Exit parent() const override { return {from_, {}}; }
    std::string realPath(const Row& row) const override { return row.id; }
    Facts describe(const Row& row) const override;

private:
    files::RecycleBin bin_;
    PlacePtr from_;
};

}  // namespace inode::browser
