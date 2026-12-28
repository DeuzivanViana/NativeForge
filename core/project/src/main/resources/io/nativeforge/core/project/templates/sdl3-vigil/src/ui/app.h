// The tabs and what is around them.
#pragma once

#include <memory>
#include <vector>

#include "ui/screen.h"

namespace vigil::ui {

class App {
public:
    App(station::Station& station, Phone& phone);

    void resize(const Viewport& viewport) { viewport_ = viewport; }
    void onPointer(PointerAction action, Point at, int64_t now);
    void onWheel(Point at, float steps) { gui_.onWheel(at, steps); }
    // The back button. False when there is nothing to go back from.
    bool onBack();
    // The program went to the background: secrets are locked again.
    void onHidden() { owner_.close(); }

    void draw(Canvas& canvas, int64_t now);
    // Nothing but a dim line of text is shown, so the screen can be drawn rarely.
    bool isDark() const { return dark_; }

private:
    void drawTabs(const Rect& area);
    void drawDark(Canvas& canvas, int64_t now);

    station::Station& station_;
    OwnerLock owner_;
    Gui gui_;
    Viewport viewport_;
    std::vector<std::unique_ptr<Screen>> screens_;
    size_t open_ = 0;
    bool dark_ = false;
};

}  // namespace vigil::ui
