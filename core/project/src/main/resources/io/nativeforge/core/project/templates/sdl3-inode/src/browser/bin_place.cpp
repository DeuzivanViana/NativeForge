#include "browser/bin_place.h"

#include "base/format.h"
#include "browser/file_rows.h"
#include "files/path.h"

namespace inode::browser {

Listing BinPlace::list(const ListOptions&) const {
    Listing listing;
    listing.ordered = true;
    for (const files::RecycleBin::Item& thrown : bin_.items()) {
        files::Item item;
        if (!files::stat(thrown.stored, item).ok()) continue;
        item.name = files::nameOf(thrown.original);
        Row row = rowOf(item, thrown.stored);
        row.detail = formatTime(thrown.deleted) + "  " + files::parentOf(thrown.original);
        listing.rows.push_back(std::move(row));
    }
    return listing;
}

Facts BinPlace::describe(const Row& row) const {
    Facts facts = factsOf(row.id);
    for (const files::RecycleBin::Item& thrown : bin_.items()) {
        if (thrown.stored != row.id) continue;
        facts.push_back({"Deleted", formatTime(thrown.deleted)});
        facts.push_back({"From", thrown.original});
    }
    return facts;
}

}  // namespace inode::browser
