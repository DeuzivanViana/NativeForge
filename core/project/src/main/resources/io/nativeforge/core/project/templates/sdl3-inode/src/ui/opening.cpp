#include "ui/opening.h"

#include <algorithm>
#include <atomic>
#include <ctime>

#include "files/operations.h"
#include "files/path.h"
#include "ui/features.h"
#include "ui/menu_sheet.h"

namespace inode::ui {
namespace {

// A new folder per unpacked file, so two with the same name never meet.
std::string newScratchFolder(const std::string& scratch) {
    static std::atomic<unsigned> count{0};
    return files::join(scratch, std::to_string(std::time(nullptr)) + "-" + std::to_string(++count));
}

// The files of the same kind around a real one, so a picture viewer can step through a folder.
std::vector<std::string> neighborsOf(const browser::Pane& pane, const browser::Row& row) {
    std::vector<std::string> paths;
    for (const browser::Row& other : pane.rows()) {
        const std::string path = pane.place().realPath(other);
        if (!other.directory && other.kind == row.kind && !path.empty()) paths.push_back(path);
    }
    return paths;
}

const FileHandler* handlerFor(const Features& features, files::Kind kind) {
    const auto found = std::find_if(features.handlers.begin(), features.handlers.end(),
                                    [kind](const FileHandler& handler) { return handler.isDefaultFor && handler.isDefaultFor(kind); });
    return found == features.handlers.end() ? nullptr : &*found;
}

}  // namespace

void withRealFile(Workbench& bench, const browser::PlacePtr& place, const browser::Row& row, std::function<void(const std::string&)> then) {
    if (const std::string path = place->realPath(row); !path.empty()) {
        then(path);
        return;
    }
    const std::string folder = newScratchFolder(bench.services().storage.scratchFolder());
    const std::string target = files::join(folder, row.name);
    bench.run(
        "Unpacking " + row.name,
        [place, row, folder, target](Progress& progress) {
            const Status status = files::makeFolders(folder);
            return status.ok() ? place->unpack(row, target, progress) : status;
        },
        onSuccess(bench, [target, then = std::move(then)] { then(target); }));
}

void openRow(Workbench& bench, browser::Pane& pane, const browser::Row& row) {
    const browser::PlacePtr place = pane.placePtr();
    if (row.directory) {
        const browser::PlacePtr inside = place->enter(row);
        if (inside) pane.go(inside, bench.browser().view());
        else bench.notify("Restore the folder to look inside");
        return;
    }
    withRealFile(bench, place, row, [&bench, place, row, neighbors = neighborsOf(pane, row)](const std::string& path) {
        const FileHandler* handler = handlerFor(bench.features(), row.kind);
        // The name does not say: look at the bytes.
        if (handler == nullptr) handler = handlerFor(bench.features(), files::sniff(path));
        if (handler != nullptr) handler->open(bench, {path, neighbors});
        else showHandlers(bench, place, row);
    });
}

void showHandlers(Workbench& bench, const browser::PlacePtr& place, const browser::Row& row) {
    std::vector<Choice> choices;
    for (const FileHandler& handler : bench.features().handlers) {
        choices.push_back({handler.label, handler.icon, [&bench, place, row, open = handler.open] {
                               withRealFile(bench, place, row, [&bench, open](const std::string& path) { open(bench, {path, {}}); });
                           }});
    }
    showMenu(bench, row.name, std::move(choices), MenuSheet::Layout::Grid);
}

void openInOtherApp(Workbench& bench, const std::string& path) {
    if (const Status status = bench.services().apps.open(path); !status.ok()) bench.notify(status.message(), Tone::Problem);
}

void share(Workbench& bench, const std::string& path) {
    if (const Status status = bench.services().apps.share(path); !status.ok()) bench.notify(status.message(), Tone::Problem);
}

}  // namespace inode::ui
