#include "ui/level_card.h"

#include <algorithm>
#include <string>
#include <utility>

namespace nightfile::ui {
namespace {

constexpr float kArrowWidth = 48;
constexpr float kBarHeight = 36;
constexpr float kBarMargin = 16;
constexpr float kStepHeight = 6;
constexpr float kStepGap = 4;
constexpr float kNumberHeight = 18;
constexpr float kNameHeight = 34;
constexpr float kDescriptionHeight = 22;

}  // namespace

void LevelCard::place(const Rect& bounds, float unit) {
    bounds_ = bounds;
    unit_ = unit;
    Rect rest = bounds;
    bar_ = rest.takeBottom(kBarHeight * unit);
    bar_ = {bar_.x + kBarMargin * unit, bar_.y, bar_.width - 2 * kBarMargin * unit, bar_.height};
    easier_.place(rest.takeLeft(kArrowWidth * unit).inset(4 * unit), unit);
    harder_.place(rest.takeRight(kArrowWidth * unit).inset(4 * unit), unit);
    text_ = rest;
}

bool LevelCard::onPointer(const PointerEvent& event) {
    if (easier_.onPointer(event)) return select(selected_ - 1);
    if (harder_.onPointer(event)) return select(selected_ + 1);
    if (event.kind == PointerEvent::Kind::Down) isBarPressed_ = bar_.contains(event.at);
    if (event.kind == PointerEvent::Kind::Cancel) isBarPressed_ = false;
    if (!isBarPressed_) return false;
    if (event.kind == PointerEvent::Kind::Up) isBarPressed_ = false;
    // Following the finger lets the bar be used as a slider too.
    const float position = (event.at.x - bar_.x) / bar_.width;
    return select(static_cast<int>(position * static_cast<float>(levels_.size())));
}

bool LevelCard::select(int level) {
    const int previous = std::exchange(selected_, std::clamp(level, 0, lastLevel()));
    easier_.setEnabled(selected_ > 0);
    harder_.setEnabled(selected_ < lastLevel());
    return selected_ != previous;
}

void LevelCard::draw(Canvas& canvas) const {
    canvas.fill(bounds_, theme::kSurface, 16 * unit_);
    easier_.draw(canvas);
    harder_.draw(canvas);

    const game::Level& level = levels_[static_cast<std::size_t>(selected_)];
    constexpr float kTextHeight = kNumberHeight + kNameHeight + kDescriptionHeight;
    Rect lines{text_.x, text_.center().y - kTextHeight * unit_ / 2 + 4 * unit_, text_.width, kTextHeight * unit_};
    canvas.text("LEVEL " + std::to_string(selected_ + 1), lines.takeTop(kNumberHeight * unit_), TextStyle::Caption, theme::kAccent, Align::Center);
    canvas.text(level.name, lines.takeTop(kNameHeight * unit_), TextStyle::Display, theme::kText, Align::Center);
    canvas.text(level.description, lines, TextStyle::Body, theme::kTextMuted, Align::Center);

    for (int step = 0; step <= lastLevel(); ++step) {
        canvas.fill(stepBounds(step), step <= selected_ ? theme::kAccent : theme::kSurfaceRaised, kStepHeight * unit_ / 2);
    }
}

Rect LevelCard::stepBounds(int level) const {
    const float width = bar_.width / static_cast<float>(levels_.size());
    const float gap = kStepGap * unit_;
    return {bar_.x + width * static_cast<float>(level) + gap / 2, bar_.center().y - kStepHeight * unit_ / 2, width - gap,
            kStepHeight * unit_};
}

}  // namespace nightfile::ui
