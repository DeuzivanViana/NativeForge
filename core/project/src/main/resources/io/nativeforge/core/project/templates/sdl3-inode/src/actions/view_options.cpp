#include "actions/actions.h"
#include "actions/support.h"
#include "ui/menu_sheet.h"

namespace inode::actions {
namespace {

using browser::SortKey;

struct KeyName {
    SortKey key;
    const char* name;
};
constexpr KeyName kKeys[] = {{SortKey::Name, "Name"}, {SortKey::Size, "Size"}, {SortKey::Date, "Date"}, {SortKey::Type, "Type"}};

const char* arrowOf(const browser::RowOrder& order) { return order.descending ? "descending" : "ascending"; }

std::string currentOrder(Workbench& bench) {
    const browser::RowOrder& order = bench.browser().view().order;
    for (const KeyName& key : kKeys) {
        if (key.key == order.key) return std::string(key.name) + ", " + arrowOf(order);
    }
    return {};
}

// Choosing the current key again turns the order around.
void chooseOrder(Workbench& bench, SortKey key) {
    browser::ViewOptions view = bench.browser().view();
    view.order = {key, view.order.key == key && !view.order.descending};
    bench.browser().setView(view);
}

void showOrders(Workbench& bench, const Target&) {
    const browser::RowOrder& order = bench.browser().view().order;
    std::vector<ui::Choice> choices;
    for (const KeyName& key : kKeys) {
        const bool current = order.key == key.key;
        choices.push_back({key.name, current ? Icon::Check : Icon::Sort, [&bench, key = key.key] { chooseOrder(bench, key); }, current ? arrowOf(order) : ""});
    }
    ui::showMenu(bench, "Sort by", std::move(choices));
}

}  // namespace

ui::Action sortRows() {
    ui::Action action{"Sort by", Icon::Sort, showOrders};
    action.detail = currentOrder;
    return action;
}

ui::Action toggleHidden() {
    ui::Action action{"Hidden files", Icon::Eye, [](Workbench& bench, const Target&) {
                          browser::ViewOptions view = bench.browser().view();
                          view.showHidden = !view.showHidden;
                          bench.browser().setView(view);
                      }};
    action.detail = [](Workbench& bench) { return bench.browser().view().showHidden ? "shown" : "not shown"; };
    return action;
}

ui::Action refresh() {
    return {"Refresh", Icon::Refresh, [](Workbench& bench, const Target&) { bench.browser().reload(); }};
}

}  // namespace inode::actions
