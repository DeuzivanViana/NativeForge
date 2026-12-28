#include "browser/browser.h"

#include <algorithm>

#include "browser/folder_place.h"
#include "files/listing.h"
#include "files/path.h"

namespace inode::browser {
namespace {

Pane paneAt(const std::string& remembered, const std::string& fallback) {
    files::Item item;
    const bool usable = !remembered.empty() && files::stat(remembered, item).ok() && item.directory;
    return Pane(folderAt(usable ? remembered : fallback));
}

// The folder a pane goes back to in the next run: places that are not folders lead to the one they came from.
std::string nearestFolder(const Pane& pane) {
    PlacePtr place = pane.placePtr();
    while (place && place->kind() != Place::Kind::Folder) place = place->parent().place;
    return place ? place->path() : std::string();
}

}  // namespace

Browser::Browser(Settings settings, const std::array<std::string, 2>& fallbacks)
    : settings_(std::move(settings)),
      panes_{paneAt(settings_.folders[0], fallbacks[0]), paneAt(settings_.folders[1], fallbacks[1])} {
    reload();
}

void Browser::reload() {
    for (Pane& pane : panes_) pane.reload(settings_.view);
}

void Browser::lookAgain() {
    for (Pane& pane : panes_) {
        if (pane.place().changesByItself()) pane.reload(settings_.view);
    }
}

void Browser::reveal(const std::string& folder, const std::string& name) {
    for (Pane& pane : panes_) {
        if (pane.place().writableFolder() == folder) pane.reveal(name);
    }
}

void Browser::setView(const ViewOptions& view) {
    settings_.view = view;
    reload();
}

bool Browser::isBookmarked(const std::string& folder) const {
    return std::find(settings_.bookmarks.begin(), settings_.bookmarks.end(), folder) != settings_.bookmarks.end();
}

void Browser::toggleBookmark(const std::string& folder) {
    if (std::erase(settings_.bookmarks, folder) == 0) settings_.bookmarks.push_back(folder);
}

Settings Browser::settings() const {
    Settings settings = settings_;
    for (size_t i = 0; i < panes_.size(); i++) settings.folders[i] = nearestFolder(panes_[i]);
    return settings;
}

}  // namespace inode::browser
