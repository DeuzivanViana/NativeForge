#pragma once

#include <set>
#include <string>
#include <vector>

#include "browser/place.h"
#include "browser/row_order.h"

namespace inode::browser {

struct ViewOptions {
    bool showHidden = false;
    RowOrder order;

    bool operator==(const ViewOptions&) const = default;
};

// One of the two panes: the place it shows, its rows, what is selected and where it has been.
class Pane {
public:
    explicit Pane(PlacePtr place) : place_(std::move(place)) {}

    const Place& place() const { return *place_; }
    PlacePtr placePtr() const { return place_; }
    const std::vector<Row>& rows() const { return rows_; }
    const std::string& error() const { return error_; }
    const std::string& summary() const { return summary_; }

    void reload(const ViewOptions& options);
    void go(PlacePtr place, const ViewOptions& options);
    // To the place above, which then shows where this one was. False at the top.
    bool goUp(const ViewOptions& options);
    bool canGoUp() const { return place_->parent().place != nullptr; }

    bool canGoBack() const { return !back_.empty(); }
    bool canGoForward() const { return !forward_.empty(); }
    void goBack(const ViewOptions& options) { travel(back_, forward_, options); }
    void goForward(const ViewOptions& options) { travel(forward_, back_, options); }

    bool isSelecting() const { return !selected_.empty(); }
    bool isSelected(const Row& row) const { return selected_.contains(row.id); }
    size_t selectedCount() const { return selected_.size(); }
    std::vector<Row> selectedRows() const;
    void toggle(const Row& row);
    void selectOnly(const Row& row) { selected_ = {row.id}; }
    void selectAll();
    void invertSelection();
    void clearSelection() { selected_.clear(); }

    // Asks the next frame to scroll to the row with this name.
    void reveal(std::string name) { reveal_ = std::move(name); }
    // The index of the row to scroll to, once, or -1.
    int takeRevealed();

    // How far the list is scrolled, in pixels. The screen owns its meaning; it is kept here to go with the history.
    float scroll = 0;

private:
    struct Visit {
        PlacePtr place;
        float scroll;
    };
    void travel(std::vector<Visit>& from, std::vector<Visit>& to, const ViewOptions& options);
    void show(PlacePtr place, const ViewOptions& options);

    PlacePtr place_;
    std::vector<Row> rows_;
    std::string error_, summary_, reveal_;
    std::set<std::string> selected_;  // row ids
    std::vector<Visit> back_, forward_;
};

}  // namespace inode::browser
