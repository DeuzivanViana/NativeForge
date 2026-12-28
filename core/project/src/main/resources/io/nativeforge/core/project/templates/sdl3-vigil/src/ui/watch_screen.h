// The camera, what was found, and the switch that arms it.
#pragma once

#include <functional>

#include "ui/screen.h"

namespace vigil::ui {

class WatchScreen final : public Screen {
public:
    // `darken` turns the screen black while the phone keeps watching.
    WatchScreen(Context context, std::function<void()> darken) : Screen(context), darken_(std::move(darken)) {}
    const char* title() const override { return "Watch"; }
    void draw(Gui& gui, const Rect& area) override;

private:
    void drawPicture(Gui& gui, const Rect& area, const watch::GuardStatus& status);
    void drawDetections(Gui& gui, const Rect& picture, const watch::GuardStatus& status);
    void drawControls(Gui& gui, const watch::GuardStatus& status);
    void arm(bool armed);

    std::function<void()> darken_;
    bool sensorView_ = false;
};

}  // namespace vigil::ui
