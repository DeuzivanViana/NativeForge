#include <algorithm>

#include "actions/actions.h"
#include "actions/support.h"
#include "ui/dialog.h"
#include "ui/recycling.h"

namespace inode::actions {
namespace {

using ui::ButtonStyle;

bool inBin(const Target& target) { return target.in(browser::Place::Kind::RecycleBin); }

void removeWith(Workbench& bench, std::string title, std::string verb, const std::vector<std::string>& paths, ui::FileWork work) {
    ui::runFileWork(bench, std::move(title), std::move(verb), std::move(work), [&bench, paths] { bench.services().storage.announceChanges(paths); });
}

void recycle(Workbench& bench, const Target& target) {
    const std::vector<std::string> paths = target.paths();
    removeWith(bench, "Moving to the recycle bin", "Recycled", paths,
               [bin = ui::recycleBinOf(bench), paths](Progress& progress, Report& report) { return bin.put(paths, progress, report); });
}

void deleteForever(Workbench& bench, const Target& target) {
    const std::vector<std::string> paths = target.paths();
    removeWith(bench, "Deleting " + nameOf(target), "Deleted", paths,
               [paths](Progress& progress, Report& report) { return files::remove(paths, progress, report); });
}

void erase(Workbench& bench, const std::vector<std::string>& stored) {
    ui::runFileWork(bench, "Deleting for good", "Deleted",
                    [bin = ui::recycleBinOf(bench), stored](Progress& progress, Report& report) { return bin.erase(stored, progress, report); });
}

void confirmErase(Workbench& bench, const std::string& question, const std::vector<std::string>& stored) {
    bench.show(std::make_unique<ui::MessageDialog>(
        bench, question, "This cannot be undone.",
        std::vector<ui::Dialog::Button>{{"Cancel"}, {"Delete forever", ButtonStyle::Danger, [&bench, stored] { erase(bench, stored); }}}));
}

void askHowToDelete(Workbench& bench, const Target& target) {
    const files::RecycleBin bin = ui::recycleBinOf(bench);
    const std::vector<std::string> paths = target.paths();
    const bool recyclable = std::all_of(paths.begin(), paths.end(), [&bin](const std::string& path) { return bin.accepts(path); });
    std::vector<ui::Dialog::Button> buttons{{"Cancel"}, {"Delete forever", ButtonStyle::Danger, [&bench, target] { deleteForever(bench, target); }}};
    if (recyclable) buttons.push_back({"Recycle", ButtonStyle::Primary, [&bench, target] { recycle(bench, target); }});
    bench.show(std::make_unique<ui::MessageDialog>(
        bench, "Delete " + nameOf(target) + "?",
        recyclable ? "What you recycle can be restored until the recycle bin is emptied." : "The recycle bin does not cover this folder: this cannot be undone.", std::move(buttons)));
}

}  // namespace

ui::Action deleteRows() {
    ui::Action action{"Delete", Icon::Delete, askHowToDelete, areOnDisk};
    action.isDangerous = true;
    return action;
}

ui::Action restoreRows() {
    return {"Restore", Icon::Restore, [](Workbench& bench, const Target& target) {
                ui::runFileWork(bench, "Restoring " + nameOf(target), "Restored",
                                [bin = ui::recycleBinOf(bench), stored = target.paths()](Progress& progress, Report& report) {
                                    return bin.restore(stored, progress, report);
                                });
            }, inBin};
}

ui::Action eraseRows() {
    ui::Action action{"Delete forever", Icon::DeleteForever, [](Workbench& bench, const Target& target) {
                          confirmErase(bench, "Delete " + nameOf(target) + " for good?", target.paths());
                      }, inBin};
    action.isDangerous = true;
    return action;
}

ui::Action emptyBin() {
    ui::Action action{"Empty recycle bin", Icon::DeleteForever, [](Workbench& bench, const Target&) {
                          std::vector<std::string> stored;
                          for (const files::RecycleBin::Item& item : ui::recycleBinOf(bench).items()) stored.push_back(item.stored);
                          if (stored.empty()) bench.notify("The recycle bin is empty");
                          else confirmErase(bench, "Empty the recycle bin?", stored);
                      }, inBin};
    action.isDangerous = true;
    return action;
}

}  // namespace inode::actions
