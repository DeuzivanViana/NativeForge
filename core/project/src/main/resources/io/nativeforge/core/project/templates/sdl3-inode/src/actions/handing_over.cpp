#include "actions/actions.h"
#include "actions/support.h"
#include "ui/opening.h"

namespace inode::actions {
namespace {

bool isOneFile(const Target& target) { return target.isOneFile(); }

using Hand = void (*)(Workbench&, const std::string& path);

// Unpacks the file first when it is inside an archive.
ui::Action handsOver(std::string label, Icon icon, Hand hand) {
    return {std::move(label), icon, [hand](Workbench& bench, const Target& target) {
                ui::withRealFile(bench, target.place, target.rows.front(), [&bench, hand](const std::string& path) { hand(bench, path); });
            }, isOneFile};
}

}  // namespace

ui::Action openWith() { return handsOver("Open with", Icon::OpenWith, ui::openInOtherApp); }

ui::Action shareRow() { return handsOver("Share", Icon::Share, ui::share); }

ui::Action openAs() {
    return {"Open as", Icon::Eye, [](Workbench& bench, const Target& target) { ui::showHandlers(bench, target.place, target.rows.front()); }, isOneFile};
}

ui::Action copyPaths() {
    return {"Copy path", Icon::File, [](Workbench& bench, const Target& target) {
                std::string text;
                for (const std::string& path : target.paths()) text += (text.empty() ? "" : "\n") + path;
                bench.services().apps.copyText(text);
                bench.notify(target.isOne() ? "Path copied" : "Paths copied");
            }, areOnDisk};
}

}  // namespace inode::actions
