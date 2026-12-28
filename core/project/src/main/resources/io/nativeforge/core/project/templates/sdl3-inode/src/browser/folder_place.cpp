#include "browser/folder_place.h"

#include "base/format.h"
#include "browser/file_rows.h"
#include "files/listing.h"
#include "files/path.h"

namespace inode::browser {

PlacePtr folderAt(const std::string& path) { return std::make_shared<FolderPlace>(path); }

std::string FolderPlace::title() const { return folder_ == "/" ? folder_ : std::string(files::nameOf(folder_)); }

Listing FolderPlace::list(const ListOptions& options) const {
    Listing listing;
    std::vector<files::Item> items;
    if (const Status status = files::list(folder_, options.showHidden, items); !status.ok()) listing.error = status.message();
    for (const files::Item& item : items) listing.rows.push_back(rowOf(item, files::join(folder_, item.name)));
    if (files::Space space; files::spaceOf(folder_, space)) listing.summary = formatSize(space.free) + " free of " + formatSize(space.total);
    return listing;
}

PlacePtr FolderPlace::enter(const Row& row) const { return folderAt(row.id); }

Place::Exit FolderPlace::parent() const {
    if (folder_ == "/") return {};
    return {folderAt(files::parentOf(folder_)), title()};
}

Facts FolderPlace::describe(const Row& row) const { return factsOf(row.id); }

}  // namespace inode::browser
