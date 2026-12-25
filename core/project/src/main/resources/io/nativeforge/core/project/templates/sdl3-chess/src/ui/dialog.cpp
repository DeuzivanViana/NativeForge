#include "ui/dialog.h"

#include <algorithm>
#include <utility>

namespace nightfile::ui {
namespace {

constexpr float kWidth = 300;
constexpr float kPadding = 20;
constexpr float kIconSize = 40;
constexpr float kTitleHeight = 34;
constexpr float kMessageHeight = 24;
constexpr float kGap = 16;
constexpr float kButtonHeight = 46;
constexpr float kButtonGap = 8;

}  // namespace

Dialog::Dialog(Icon icon, std::string title, std::string message, std::vector<Action> actions)
    : icon_(icon), title_(std::move(title)), message_(std::move(message)), actions_(std::move(actions)) {
    for (const Action& action : actions_) buttons_.emplace_back(action.label, action.style);
}

void Dialog::resize(const Viewport& viewport) {
    unit_ = viewport.unit;
    screen_ = viewport.area;
    const auto buttonCount = static_cast<float>(buttons_.size());
    const float height = kPadding * 2 + kIconSize + kGap / 2 + kTitleHeight + kMessageHeight + kGap +
                         buttonCount * kButtonHeight + (buttonCount - 1) * kButtonGap;
    const float width = std::min(kWidth * unit_, screen_.width);
    const Point center = screen_.center();
    card_ = {center.x - width / 2, center.y - height * unit_ / 2, width, height * unit_};

    Rect content = card_.inset(kPadding * unit_);
    for (std::size_t index = buttons_.size(); index-- > 0;) {
        buttons_[index].place(content.takeBottom(kButtonHeight * unit_), unit_);
        content.takeBottom(kButtonGap * unit_);
    }
}

void Dialog::draw(Canvas& canvas) const {
    constexpr float kBeyondSafeArea = 1000;  // the scrim also covers the system bars
    canvas.fill(screen_.inset(-kBeyondSafeArea), theme::kScrim);
    canvas.fill(card_, theme::kSurface, 20 * unit_);
    Rect content = card_.inset(kPadding * unit_);
    canvas.icon(icon_, Rect::squareAround(content.takeTop(kIconSize * unit_).center(), kIconSize * unit_), theme::kAccent);
    content.takeTop(kGap / 2 * unit_);
    canvas.text(title_, content.takeTop(kTitleHeight * unit_), TextStyle::Display, theme::kText, Align::Center);
    canvas.text(message_, content.takeTop(kMessageHeight * unit_), TextStyle::Body, theme::kTextMuted, Align::Center);
    for (const Button& button : buttons_) button.draw(canvas);
}

Dialog::Response Dialog::onPointer(const PointerEvent& event) {
    for (std::size_t index = 0; index < buttons_.size(); ++index) {
        if (buttons_[index].onPointer(event)) return {true, actions_[index].run};
    }
    const bool isOutside = !card_.contains(event.at);
    if (event.kind == PointerEvent::Kind::Down) isPressedOutside_ = isOutside;
    const bool closes = event.kind == PointerEvent::Kind::Up && std::exchange(isPressedOutside_, false) && isOutside;
    return {closes, {}};
}

}  // namespace nightfile::ui
