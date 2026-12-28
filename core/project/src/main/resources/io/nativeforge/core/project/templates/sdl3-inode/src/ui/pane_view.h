#pragma once

#include "browser/browser.h"
#include "ui/painter.h"
#include "ui/workbench.h"

namespace inode::ui {

// Draws one pane: its path, a line with totals, and the list.
class PaneView {
public:
    PaneView(Workbench& bench, int index) : bench_(bench), index_(index) {}

    // `beside`: the other pane is on the screen too, so this one is a card and says whether it is the active one.
    void draw(Painter& painter, Rect rect, bool beside);

private:
    browser::Pane& pane() { return bench_.browser().pane(index_); }
    void activate() { bench_.browser().activate(index_); }

    void drawPath(Painter& painter, const Rect& rect, bool beside);
    void drawTotals(Painter& painter, const Rect& rect);
    void drawList(Painter& painter, const Rect& rect);
    void drawRow(Painter& painter, const browser::Row& row, const Rect& rect, const Rect& visible);
    void drawParentRow(Painter& painter, const Rect& rect, const Rect& visible);
    void drawTile(Painter& painter, const browser::Row& row, const Rect& tile, bool selected);
    void drawEmpty(Painter& painter, const Rect& rect);
    void showAncestors();
    void showRowMenu(const browser::Row& row);

    Workbench& bench_;
    int index_;
};

}  // namespace inode::ui
