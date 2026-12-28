#pragma once

#include <array>

#include "ui/layer.h"
#include "ui/pane_view.h"
#include "ui/workbench.h"

namespace inode::ui {

// The main screen: the panes side by side, or one at a time as tabs, between a top bar and a floating
// bar. A screen that is not tall enough for both bars has everything in the top one.
class BrowserScreen final : public Layer {
public:
    explicit BrowserScreen(Workbench& bench) : bench_(bench), panes_{PaneView(bench, 0), PaneView(bench, 1)} {}

    void draw(Painter& painter) override;
    bool onBack() override;
    void onKey(Key key) override;

private:
    // Each returns the room left in the middle.
    Rect drawTopBar(Painter& painter, Rect rect);
    Rect drawSelectionBar(Painter& painter, Rect rect);
    void drawBottomTools(Painter& painter, const Rect& rect);
    void drawTabs(Painter& painter, const Rect& rect);
    void drawAccessCard(Painter& painter, Rect& area);
    void drawPanes(Painter& painter, const Rect& area);
    void drawNavigation(Painter& painter, Rect rect);
    void drawRowActions(Painter& painter, const Rect& rect);
    bool showsBoth(const Viewport& viewport) const;
    void swiped(int direction);

    Workbench& bench_;
    std::array<PaneView, 2> panes_;
};

}  // namespace inode::ui
