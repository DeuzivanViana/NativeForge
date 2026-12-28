#include "browser/apps_place.h"

#include <algorithm>

#include "base/format.h"
#include "files/listing.h"

namespace inode::browser {

Listing AppsPlace::list(const ListOptions& options) const {
    Listing listing;
    for (const InstalledApp& app : apps_) {
        // The hundreds of apps that came with the phone are hidden like hidden files.
        if (app.system && !options.showHidden) continue;
        files::Item item;
        if (!files::stat(app.path, item).ok()) continue;
        Row row;
        row.name = app.info.label;
        row.id = app.info.id;
        row.detail = app.info.version + "  " + app.info.id;
        row.size = item.size;
        row.modified = app.updated;
        row.kind = files::Kind::Package;
        listing.rows.push_back(std::move(row));
    }
    if (!complete_) listing.summary = "Android hides the others: export with \"Installed apps\"";
    else if (!options.showHidden) listing.summary = "without system apps";
    return listing;
}

const InstalledApp* AppsPlace::find(const Row& row) const {
    const auto found = std::find_if(apps_.begin(), apps_.end(), [&row](const InstalledApp& app) { return app.info.id == row.id; });
    return found == apps_.end() ? nullptr : &*found;
}

std::string AppsPlace::realPath(const Row& row) const {
    const InstalledApp* app = find(row);
    return app == nullptr ? std::string() : app->path;
}

Facts AppsPlace::describe(const Row& row) const {
    const InstalledApp* app = find(row);
    if (app == nullptr) return {};
    return {{"Package", app->info.id},
            {"Version", app->info.version + "  (" + std::to_string(app->info.versionCode) + ")"},
            {"Runs on", format("API %d or newer", app->info.minSdk)},
            {"Made for", format("API %d", app->info.targetSdk)},
            {"Updated", formatTime(app->updated)},
            {"Kind", app->system ? "Came with the phone" : "Installed"},
            {"APK files", std::to_string(app->parts)},
            {"File", app->path + "  (" + formatSize(row.size) + ")"}};
}

}  // namespace inode::browser
