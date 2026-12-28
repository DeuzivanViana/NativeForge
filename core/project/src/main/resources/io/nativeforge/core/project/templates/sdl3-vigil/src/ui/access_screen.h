// How to get in: the web panel's address and code, and the pairing of the ESP32. Only the owner sees them.
#pragma once

#include "ui/screen.h"

namespace vigil::ui {

class AccessScreen final : public Screen {
public:
    using Screen::Screen;
    const char* title() const override { return "Access"; }
    void draw(Gui& gui, const Rect& area) override;

private:
    void drawPanel(Gui& gui);
    void drawDevice(Gui& gui);
    void drawKeys(Gui& gui);

    std::string message_;
    bool confirmsReset_ = false;
};

}  // namespace vigil::ui
