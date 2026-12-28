#include "actions/actions.h"
#include "actions/support.h"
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

}  // namespace

ui::Action renameRow() { return {"Rename", Icon::Rename, askNewName, isOneOnDisk}; }

ui::Action newFolder() { return creates("New folder", Icon::NewFolder, files::makeFolder); }

ui::Action newFile() { return creates("New file", Icon::NewFile, files::makeFile); }

}  // namespace inode::actions
