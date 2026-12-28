#include "actions/actions.h"
#include "actions/support.h"
#include "base/format.h"
#include "files/path.h"
#include "ui/menu_sheet.h"

namespace inode::actions {
namespace {

using files::Conflict;

// How one kind of transfer differs from the others.
struct Transfer {
    std::string verb, doing, done;  // "Copy", "Copying", "Copied"
    Icon icon;
    std::function<Status(const Target&, const std::string& destination, Conflict, Progress&, Report&)> work;
    bool canDuplicate = false;  // it makes sense in the folder the files are in
};

Status copyRows(const Target& target, const std::string& destination, Conflict conflict, Progress& progress, Report& report) {
    return target.place->copyTo(destination, target.rows, conflict, progress, report);
}

Status moveRows(const Target& target, const std::string& destination, Conflict conflict, Progress& progress, Report& report) {
    return files::move(target.paths(), destination, conflict, progress, report);
}

void start(Workbench& bench, const Transfer& transfer, const Target& target, const std::string& destination, Conflict conflict) {
    std::vector<std::string> changed;
    for (const browser::Row& row : target.rows) {
        changed.push_back(files::join(destination, row.name));
        // A moved file also went away from where it was.
        if (const std::string source = target.place->realPath(row); !source.empty()) changed.push_back(source);
    }
    ui::runFileWork(
        bench, transfer.doing + " " + nameOf(target), transfer.done,
        [work = transfer.work, target, destination, conflict](Progress& progress, Report& report) {
            return work(target, destination, conflict, progress, report);
        },
        [&bench, destination, name = target.rows.front().name, changed] {
            bench.services().storage.announceChanges(changed);
            bench.browser().reveal(destination, name);
            bench.browser().active().clearSelection();
        });
}

// Asks before starting: with one pane on the screen, where the files go is out of sight.
void ask(Workbench& bench, const Transfer& transfer, const Target& target) {
    const std::string destination = bench.browser().other().place().writableFolder();
    if (destination.empty()) {
        bench.notify("The other pane is not in a folder that can be written to", Tone::Problem);
        return;
    }
    const auto choice = [&](std::string label, Icon icon, Conflict conflict) {
        return ui::Choice{std::move(label), icon, [&bench, transfer, target, destination, conflict] { start(bench, transfer, target, destination, conflict); }};
    };
    const std::string title = transfer.verb + " " + nameOf(target);
    const bool sameFolder = target.isReal() && folderOf(target) == destination;
    if (sameFolder) {
        if (transfer.canDuplicate) ui::showMenu(bench, title, {choice("Make a copy here", transfer.icon, Conflict::KeepBoth)}, ui::MenuSheet::Layout::List,
                                                "Both panes show this folder.");
        else bench.notify("Both panes show this folder. Open another one in the other pane first.", Tone::Problem);
        return;
    }
    const std::vector<std::string> taken = target.place->conflicts(target.rows, destination);
    if (taken.empty()) {
        ui::showMenu(bench, title, {choice(transfer.verb, transfer.icon, Conflict::KeepBoth)}, ui::MenuSheet::Layout::List, "To " + destination);
        return;
    }
    const std::string which = taken.size() == 1 ? taken.front() + " exists" : format("%zu names exist", taken.size());
    ui::showMenu(bench, title,
                 {choice("Keep both", Icon::Add, Conflict::KeepBoth), choice("Skip what exists", Icon::Next, Conflict::Skip),
                  choice("Replace", Icon::Swap, Conflict::Overwrite)},
                 ui::MenuSheet::Layout::List, which + " in " + destination);
}

ui::Action actionFor(Transfer transfer, std::function<bool(const Target&)> isOffered) {
    ui::Action action{transfer.verb, transfer.icon, [transfer](Workbench& bench, const Target& target) { ask(bench, transfer, target); }, std::move(isOffered)};
    return action;
}

}  // namespace

ui::Action copyToOther() { return actionFor({"Copy", "Copying", "Copied", Icon::Copy, copyRows, true}, areOnDisk); }

ui::Action moveToOther() { return actionFor({"Move", "Moving", "Moved", Icon::Move, moveRows}, areOnDisk); }

ui::Action extractToOther() {
    return actionFor({"Extract", "Extracting", "Extracted", Icon::Extract, copyRows},
                     [](const Target& target) { return target.in(browser::Place::Kind::Archive); });
}

}  // namespace inode::actions
