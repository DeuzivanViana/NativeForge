#include "ui/drawer.h"

#include <algorithm>

#include "base/format.h"
#include "browser/bin_place.h"
#include "browser/folder_place.h"
#include "files/listing.h"
#include "files/path.h"
#include "ui/brand.h"
#include "ui/features.h"
#include "ui/recycling.h"

namespace inode::ui {
namespace {

constexpr float kWidth = 292, kMostOfScreen = 0.86f;
constexpr float kEntryHeight = 48, kVolumeHeight = 82, kGap = 6;

}  // namespace

Drawer::Drawer(Workbench& bench) : bench_(bench) {
    const browser::Storage& storage = bench.services().storage;
    Section volumes{"Storage", {}}, bookmarks{"Bookmarks", {}}, places{"Places", {}};
    for (const browser::Volume& volume : storage.volumes()) {
        Entry entry = entryFor(volume.name, volume.removable ? Icon::SdCard : Icon::Storage, volume.path);
        entry.used = 0;
        if (files::Space space; files::spaceOf(volume.path, space) && space.total > 0) {
            entry.used = 1 - static_cast<float>(space.free) / static_cast<float>(space.total);
            entry.space = formatSize(space.free) + " free of " + formatSize(space.total);
        }
        volumes.entries.push_back(std::move(entry));
    }
    for (const std::string& folder : bench.browser().bookmarks()) {
        bookmarks.entries.push_back(entryFor(folder == "/" ? folder : std::string(files::nameOf(folder)), Icon::Bookmarked, folder));
    }
    places.entries.push_back({"Recycle bin", Icon::RecycleBin, [&bench] {
                                  browser::Browser& browser = bench.browser();
                                  browser.open(std::make_shared<browser::BinPlace>(recycleBinOf(bench), browser.active().placePtr()));
                              }});
    for (const Action& place : bench.features().forDrawer) {
        places.entries.push_back({place.label, place.icon, [&bench, run = place.run] { run(bench, {bench.browser().active().placePtr(), {}}); }});
    }
    for (const browser::Volume& shortcut : storage.shortcuts()) places.entries.push_back(entryFor(shortcut.name, Icon::Folder, shortcut.path));
    sections_ = {std::move(volumes), std::move(bookmarks), std::move(places)};
}

Drawer::Entry Drawer::entryFor(std::string label, Icon icon, const std::string& folder) const {
    return {std::move(label), icon, [&bench = bench_, folder] { bench.browser().open(browser::folderAt(folder)); }};
}

void Drawer::draw(Painter& p) {
    const Viewport& view = p.viewport();
    const float shown = entrance_.progress(p.now());
    p.fill(view.screen, color::dim.withAlpha(0.66f * shown));
    p.touch().cover();
    p.touch().onTap(view.screen, [this] { bench_.close(*this); });
    p.touch().onSwipe(view.screen, [this](int direction) {
        if (direction < 0) bench_.close(*this);
    });

    const float width = std::min(p.u(kWidth), view.safe.w * kMostOfScreen);
    const float x = view.safe.x - (1 - shown) * width;
    // The panel goes past the left edge, so only its right corners look round.
    const float hidden = view.safe.x + p.u(radius::sheet) + 1;
    const Rect panel{x - hidden, view.screen.y - 1, width + hidden, view.screen.h + 2};
    p.fill(panel, color::surface, radius::sheet);
    p.outline(panel, color::line, radius::sheet);
    p.touch().onTap(panel, [] {});

    Rect content{x + p.u(size::gutter), view.safe.y, width - 2 * p.u(size::gutter), view.safe.h};
    drawBrand(p, content.cutTop(p.u(size::bar)).inset(p.u(4), 0));
    p.touch().onScroll(content, &scroll_, contentHeight_ - content.h);
    const ClipScope clip(p, content);
    float y = content.y - scroll_;
    for (const Section& section : sections_) {
        if (!section.entries.empty()) y += drawSection(p, section, content.x, y, content.w, content);
    }
    contentHeight_ = y + scroll_ - content.y + p.u(size::gutter);
}

float Drawer::drawSection(Painter& p, const Section& section, float x, float y, float width, const Rect& visible) {
    const float top = y;
    y += p.u(8);
    p.label(Font::Small, section.title, {x + p.u(4), y}, color::accent, width);
    y += p.height(Font::Small) + p.u(8);
    for (const Entry& entry : section.entries) y += drawEntry(p, entry, x, y, width, visible) + p.u(kGap);
    return y + p.u(4) - top;
}

float Drawer::drawEntry(Painter& p, const Entry& entry, float x, float y, float width, const Rect& visible) {
    const bool isVolume = entry.used >= 0;
    const Rect card{x, y, width, p.u(isVolume ? kVolumeHeight : kEntryHeight)};
    const Rect touchable = card.intersected(visible);
    if (touchable.h <= 0) return card.h;
    p.fill(card, color::raised, radius::medium);
    Rect content = card.inset(p.u(12), 0);
    Rect head = isVolume ? content.cutTop(p.u(40)) : content;
    p.icon(entry.icon, head.cutLeft(p.u(24)), color::accent);
    head.cutLeft(p.u(10));
    p.labelLeft(head, Font::Body, entry.label, color::text, Elide::Middle);
    if (isVolume) {
        p.progressBar(content.cutTop(p.u(6)), entry.used);
        content.cutTop(p.u(6));
        p.label(Font::Small, entry.space, {content.x, content.y}, color::muted, content.w);
    }
    p.touch().onTap(touchable, [this, entry] {
        bench_.close(*this);
        entry.open();
    });
    return card.h;
}

}  // namespace inode::ui
