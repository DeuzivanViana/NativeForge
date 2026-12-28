#include "browser/search_place.h"

#include "browser/file_rows.h"
#include "browser/folder_place.h"
#include "files/path.h"
#include "files/search.h"

namespace inode::browser {

Listing SearchPlace::list(const ListOptions&) const {
    Listing listing;
    for (const std::string& path : found_) {
        files::Item item;
        if (!files::stat(path, item).ok()) continue;
        Row row = rowOf(item, path);
        // Where it is matters more here than its permissions.
        const std::string parent = files::parentOf(path);
        row.detail = parent == folder_ ? "." : parent.substr(folder_ == "/" ? 1 : folder_.size() + 1);
        listing.rows.push_back(std::move(row));
    }
    if (found_.size() >= files::kMostResults) listing.summary = "stopped at the limit";
    return listing;
}

PlacePtr SearchPlace::enter(const Row& row) const { return folderAt(row.id); }

Facts SearchPlace::describe(const Row& row) const { return factsOf(row.id); }

}  // namespace inode::browser
