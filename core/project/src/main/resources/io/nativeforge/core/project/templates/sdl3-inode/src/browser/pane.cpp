#include "browser/pane.h"

#include <algorithm>

namespace inode::browser {
namespace {

constexpr size_t kLongestHistory = 64;

}  // namespace

void Pane::reload(const ViewOptions& options) {
    Listing listing = place_->list({options.showHidden});
    rows_ = std::move(listing.rows);
    error_ = std::move(listing.error);
    summary_ = std::move(listing.summary);
    if (!listing.ordered) sortRows(rows_, options.order);

    std::set<std::string> present;
    for (const Row& row : rows_) {
        if (isSelected(row)) present.insert(row.id);
    }
    selected_ = std::move(present);
}

void Pane::go(PlacePtr place, const ViewOptions& options) {
    back_.push_back({place_, scroll});
    if (back_.size() > kLongestHistory) back_.erase(back_.begin());
    forward_.clear();
    show(std::move(place), options);
}

bool Pane::goUp(const ViewOptions& options) {
    Place::Exit exit = place_->parent();
    if (!exit.place) return false;
    go(std::move(exit.place), options);
    reveal(std::move(exit.reveal));
    return true;
}

void Pane::travel(std::vector<Visit>& from, std::vector<Visit>& to, const ViewOptions& options) {
    if (from.empty()) return;
    Visit visit = std::move(from.back());
    from.pop_back();
    to.push_back({place_, scroll});
    show(std::move(visit.place), options);
    scroll = visit.scroll;
}

void Pane::show(PlacePtr place, const ViewOptions& options) {
    place_ = std::move(place);
    scroll = 0;
    selected_.clear();
    reveal_.clear();
    reload(options);
}

std::vector<Row> Pane::selectedRows() const {
    std::vector<Row> out;
    std::copy_if(rows_.begin(), rows_.end(), std::back_inserter(out), [this](const Row& row) { return isSelected(row); });
    return out;
}

void Pane::toggle(const Row& row) {
    if (selected_.erase(row.id) == 0) selected_.insert(row.id);
}

void Pane::selectAll() {
    for (const Row& row : rows_) selected_.insert(row.id);
}

void Pane::invertSelection() {
    for (const Row& row : rows_) toggle(row);
}

int Pane::takeRevealed() {
    if (reveal_.empty()) return -1;
    const std::string name = std::exchange(reveal_, {});
    const auto row = std::find_if(rows_.begin(), rows_.end(), [&name](const Row& r) { return r.name == name; });
    return row == rows_.end() ? -1 : static_cast<int>(row - rows_.begin());
}

}  // namespace inode::browser
