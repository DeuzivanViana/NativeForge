#include "ui/features.h"

#include <algorithm>

#include "ui/menu_sheet.h"

namespace inode::ui {

bool Target::isReal() const {
    return std::all_of(rows.begin(), rows.end(), [this](const browser::Row& row) { return !place->realPath(row).empty(); });
}

std::vector<std::string> Target::paths() const {
    std::vector<std::string> out;
    for (const browser::Row& row : rows) out.push_back(place->realPath(row));
    return out;
}

std::vector<Choice> choicesFor(Workbench& bench, const std::vector<Action>& all, const Target& target) {
    std::vector<Choice> choices;
    for (const Action& action : all) {
        if (!action.isOffered(target)) continue;
        Choice choice{action.label, action.icon, [&bench, run = action.run, target] { run(bench, target); }};
        choice.isDangerous = action.isDangerous;
        if (action.detail) choice.detail = action.detail(bench);
        choices.push_back(std::move(choice));
    }
    return choices;
}

}  // namespace inode::ui
