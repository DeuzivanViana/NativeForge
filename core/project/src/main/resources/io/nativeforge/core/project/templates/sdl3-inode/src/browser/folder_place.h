#pragma once

#include "browser/place.h"

namespace inode::browser {

class FolderPlace final : public Place {
public:
    explicit FolderPlace(std::string folder) : folder_(std::move(folder)) {}

    Kind kind() const override { return Kind::Folder; }
    std::string path() const override { return folder_; }
    std::string title() const override;
    Listing list(const ListOptions& options) const override;
    PlacePtr enter(const Row& row) const override;
    Exit parent() const override;
    std::string writableFolder() const override { return folder_; }
    std::string realPath(const Row& row) const override { return row.id; }
    Facts describe(const Row& row) const override;

private:
    std::string folder_;
};

PlacePtr folderAt(const std::string& path);

}  // namespace inode::browser
