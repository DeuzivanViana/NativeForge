// What was recorded, and the journal.
#pragma once

#include "ui/screen.h"

namespace vigil::ui {

class EventsScreen final : public Screen {
public:
    using Screen::Screen;
    const char* title() const override { return "Events"; }
    void draw(Gui& gui, const Rect& area) override;

private:
    void drawRecordings(Gui& gui);
    void drawJournal(Gui& gui);

    bool journal_ = false;
};

}  // namespace vigil::ui
