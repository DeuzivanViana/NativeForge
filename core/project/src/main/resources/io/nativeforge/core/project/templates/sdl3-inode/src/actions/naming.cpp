#include <algorithm>

#include "actions/actions.h"
#include "actions/support.h"
#include "base/format.h"
#include "files/batch_rename.h"
#include "files/path.h"
#include "ui/form_dialog.h"

namespace inode::actions {
namespace {

using Make = Status (*)(const std::string& path);

// Asks for a name and makes something with it in the folder on the screen.
ui::Action creates(std::string label, Icon icon, Make make) {
    const auto run = [label, make](Workbench& bench, const Target& target) {
        ui::askText(bench, label, "", [&bench, make, folder = target.place->writableFolder()](const std::string& name) {
            if (const Status valid = files::checkName(name); !valid.ok()) return valid;
            const std::string path = files::join(folder, name);
            const Status made = make(path);
            if (made.ok()) showChanged(bench, path);
            return made;
        });
    };
    return {label, icon, run, [](const Target& target) { return !target.place->writableFolder().empty(); }};
}

void askNewName(Workbench& bench, const Target& target) {
    const browser::Row& row = target.rows.front();
    const std::string from = target.place->realPath(row);
    ui::askText(bench, "Rename", std::string(files::nameOf(from)), [&bench, from](const std::string& name) {
        if (const Status valid = files::checkName(name); !valid.ok()) return valid;
        const std::string to = files::join(files::parentOf(from), name);
        const Status renamed = files::rename(from, to);
        if (!renamed.ok()) return renamed;
        bench.services().storage.announceChanges({from});
        bench.browser().active().clearSelection();
        showChanged(bench, to);
        return renamed;
    });
}

// ---------------------------------------------------------------- many at once

constexpr size_t kPreviewed = 3;

files::RenameRule ruleFrom(const ui::FormDialog::Answer& answer) {
    enum { Pattern, Find, Replace };
    files::RenameRule rule;
    rule.pattern = answer.texts[Pattern];
    rule.find = answer.texts[Find];
    rule.replace = answer.texts[Replace];
    return rule;
}

std::string previewOf(const std::vector<files::Renaming>& plan) {
    std::string text;
    for (size_t i = 0; i < std::min(plan.size(), kPreviewed); i++) {
        text += std::string(files::nameOf(plan[i].from)) + "\n  " + std::string(files::nameOf(plan[i].to)) + "\n";
    }
    if (plan.size() > kPreviewed) text += format("and %zu more", plan.size() - kPreviewed);
    return text;
}

void renameAll(Workbench& bench, const std::vector<files::Renaming>& plan) {
    ui::runFileWork(
        bench, format("Renaming %zu items", plan.size()), "Renamed",
        [plan](Progress& progress, Report& report) {
            files::renameAll(plan, progress, report);
            return Status::success();
        },
        [&bench, plan] {
            std::vector<std::string> changed;
            for (const files::Renaming& renaming : plan) changed.insert(changed.end(), {renaming.from, renaming.to});
            bench.services().storage.announceChanges(changed);
            bench.browser().active().clearSelection();
            bench.browser().reveal(files::parentOf(plan.front().to), std::string(files::nameOf(plan.front().to)));
        });
}

void askRule(Workbench& bench, const Target& target) {
    auto dialog = std::make_unique<ui::FormDialog>(
        bench, "Rename " + nameOf(target), "Rename",
        std::vector<ui::FormDialog::Field>{{"New name: * is the old one, ### a number", "*"}, {"Find in the old name", ""}, {"Replace it with", ""}},
        std::vector<ui::FormDialog::Switch>{}, [&bench, paths = target.paths()](const ui::FormDialog::Answer& answer) {
            const std::vector<files::Renaming> plan = files::planRenames(paths, ruleFrom(answer));
            const Status possible = files::checkRenames(plan);
            if (possible.ok()) renameAll(bench, plan);
            return possible;
        });
    dialog->setPreview([paths = target.paths()](const ui::FormDialog::Answer& answer) { return previewOf(files::planRenames(paths, ruleFrom(answer))); });
    bench.show(std::move(dialog));
}

}  // namespace

ui::Action renameRows() {
    return {"Rename", Icon::Rename, askRule, [](const Target& target) { return target.rows.size() > 1 && areOnDisk(target); }};
}

ui::Action renameRow() { return {"Rename", Icon::Rename, askNewName, isOneOnDisk}; }

ui::Action newFolder() { return creates("New folder", Icon::NewFolder, files::makeFolder); }

ui::Action newFile() { return creates("New file", Icon::NewFile, files::makeFile); }

}  // namespace inode::actions
