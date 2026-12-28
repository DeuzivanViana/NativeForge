#include "ui/app.h"

#include <cmath>

#include "base/clock.h"
#include "ui/access_screen.h"
#include "ui/events_screen.h"
#include "ui/settings_screen.h"
#include "ui/theme.h"
#include "ui/watch_screen.h"
#include "ui/words.h"

namespace vigil::ui {

App::App(station::Station& station, Phone& phone) : station_(station), owner_(phone) {
    const Context context{station, phone, owner_};
    screens_.push_back(std::make_unique<WatchScreen>(context, [this] { dark_ = true; }));
    screens_.push_back(std::make_unique<EventsScreen>(context));
    screens_.push_back(std::make_unique<SettingsScreen>(context));
    screens_.push_back(std::make_unique<AccessScreen>(context));
}

void App::onPointer(PointerAction action, Point at, int64_t now) {
    if (dark_) {
        if (action == PointerAction::Up) dark_ = false;
        return;
    }
    gui_.onPointer(action, at, now);
}

bool App::onBack() {
    if (dark_) {
        dark_ = false;
        return true;
    }
    if (open_ == 0) return false;
    open_ = 0;
    return true;
}

void App::draw(Canvas& canvas, int64_t now) {
    owner_.update(now);
    if (dark_) {
        drawDark(canvas, now);
        return;
    }
    gui_.begin(canvas, viewport_, now);
    canvas.fill(viewport_.screen, color::ground, 0);
    Rect area = viewport_.safe;
    const Rect tabs = area.cutBottom(gui_.px(size::tabs));
    screens_[open_]->draw(gui_, area);
    drawTabs(tabs);
    gui_.end();
}

void App::drawTabs(const Rect& area) {
    Canvas& canvas = gui_.canvas();
    canvas.fill({viewport_.screen.x, area.y, viewport_.screen.w, viewport_.screen.bottom() - area.y}, color::surface, 0);
    Rect rest = area;
    const float width = area.w / static_cast<float>(screens_.size());
    for (size_t i = 0; i < screens_.size(); i++) {
        const Rect tab = rest.cutLeft(width);
        const bool isOpen = i == open_;
        if (isOpen) canvas.fill(tab.inset(gui_.px(6), gui_.px(8)), color::raised, gui_.px(size::radius));
        gui_.textIn(tab, screens_[i]->title(), Font::Body, isOpen ? color::text : color::muted, 0.5f);
        if (gui_.tapped(tab)) open_ = i;
    }
}

// The text wanders, so it does not burn into the screen of a phone that stands there for months.
void App::drawDark(Canvas& canvas, int64_t now) {
    constexpr double kMinute = 60'000;
    canvas.fill(viewport_.screen, color::black, 0);
    const watch::GuardStatus status = station_.guard().status();
    const std::string text = clockTime(wallSeconds()) + (!status.cameraWorks ? "  camera off" : status.settings.armed ? "  armed" : "  disarmed");
    const auto wander = [now](double minutes) { return static_cast<float>(0.5 + 0.5 * std::sin(static_cast<double>(now) / (minutes * kMinute))); };
    const Rect& safe = viewport_.safe;
    const float x = safe.x + (safe.w - canvas.textWidth(Font::Small, text)) * wander(3.1), y = safe.y + (safe.h - canvas.textHeight(Font::Small)) * wander(4.7);
    canvas.text(Font::Small, text, {x, y}, color::line);
}

}  // namespace vigil::ui
