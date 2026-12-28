#include "actions/actions.h"
#include "actions/support.h"
#include "browser/folder_place.h"
#include "files/listing.h"
#include "ui/dialog.h"
#include "ui/form_dialog.h"

namespace inode::actions {
namespace {

void askFolder(Workbench& bench, const Target& target) {
    ui::askText(bench, "Go to folder", target.place->writableFolder(), [&bench](const std::string& typed) {
        if (typed.empty() || typed.front() != '/') return Status::failure("Type a path from the root, such as /system/etc");
        // Without a slash at the end, so paths compare equal.
        const std::string folder = typed.substr(0, std::max<size_t>(1, typed.find_last_not_of('/') + 1));
        files::Item item;
        if (const Status found = files::stat(folder, item); !found.ok()) return found;
        if (!item.directory) return Status::failure(folder + " is not a folder");
        bench.browser().open(browser::folderAt(folder));
        return Status::success();
    });
}

void showAbout(Workbench& bench, const Target&) {
    const browser::Services& services = bench.services();
    browser::Facts facts{{"Inode", "An expert file manager for the phone, in C++20 on SDL3. Made with NativeForge: docs/ARCHITECTURE.md in the project "
                                   "says how to add to it."}};
    for (const browser::Volume& volume : services.storage.volumes()) facts.push_back({volume.name, volume.path});
    facts.push_back({"Unpacked files", services.storage.scratchFolder()});
    ui::showFacts(bench, "About", std::move(facts));
}

}  // namespace

ui::Action goToFolder() { return {"Go to folder", Icon::GoTo, askFolder}; }

ui::Action openHereInOther() {
    return {"Open in the other pane", Icon::Mirror, [](Workbench& bench, const Target&) {
                bench.browser().openHereInOther();
                bench.notify("Both panes show this place");
            }};
}

ui::Action bookmarkRow() {
    return {"Bookmark", Icon::Bookmark, [](Workbench& bench, const Target& target) {
                const std::string folder = target.place->realPath(target.rows.front());
                bench.browser().toggleBookmark(folder);
                bench.notify(bench.browser().isBookmarked(folder) ? "Added to the side panel" : "Removed from the side panel");
            }, [](const Target& target) { return isOneOnDisk(target) && target.rows.front().directory; }};
}

ui::Action about() { return {"About", Icon::Info, showAbout}; }

}  // namespace inode::actions
