// Quality, sensitivity and what starts a recording.
#pragma once

#include "ui/screen.h"

namespace vigil::ui {

class SettingsScreen final : public Screen {
public:
    using Screen::Screen;
    const char* title() const override { return "Settings"; }
    void draw(Gui& gui, const Rect& area) override;
};

}  // namespace vigil::ui
