#include "ui/button.h"

namespace nightfile::ui {
namespace {

constexpr float kCornerRadius = 12;
constexpr float kIconSize = 22;
constexpr float kCaptionHeight = 14;
constexpr float kGap = 3;

}  // namespace

bool Button::onPointer(const PointerEvent& event) {
    const bool isInside = enabled_ && bounds_.contains(event.at);
    switch (event.kind) {
        case PointerEvent::Kind::Down: pressed_ = isInside; return false;
        case PointerEvent::Kind::Move: pressed_ = pressed_ && isInside; return false;
        case PointerEvent::Kind::Cancel: pressed_ = false; return false;
        case PointerEvent::Kind::Up: break;
    }
    const bool clicked = pressed_ && isInside;
    pressed_ = false;
    return clicked;
}

void Button::draw(Canvas& canvas) const {
    canvas.fill(bounds_, backgroundColor(), kCornerRadius * unit_);
    if (icon_) drawIconAboveLabel(canvas, contentColor());
    else drawLabelOnly(canvas, contentColor());
}

void Button::drawLabelOnly(Canvas& canvas, Rgba color) const {
    canvas.text(label_, bounds_, TextStyle::Strong, color, Align::Center);
}

void Button::drawIconAboveLabel(Canvas& canvas, Rgba color) const {
    const float iconSize = kIconSize * unit_;
    if (label_.empty()) {
        canvas.icon(*icon_, Rect::squareAround(bounds_.center(), iconSize), color);
        return;
    }
    const float caption = kCaptionHeight * unit_;
    const float top = bounds_.center().y - (iconSize + kGap * unit_ + caption) / 2;
    canvas.icon(*icon_, Rect::squareAround({bounds_.center().x, top + iconSize / 2}, iconSize), color);
    canvas.text(label_, {bounds_.x, top + iconSize + kGap * unit_, bounds_.width, caption}, TextStyle::Caption, color, Align::Center);
}

Rgba Button::contentColor() const {
    if (!enabled_) return theme::kTextDisabled;
    switch (style_) {
        case Style::Primary: return theme::kOnAccent;
        case Style::Danger: return theme::kDanger;
        case Style::Plain: return pressed_ ? theme::kText : theme::kTextMuted;
        case Style::Raised: break;
    }
    return theme::kText;
}

Rgba Button::backgroundColor() const {
    constexpr std::uint8_t kPressedAlpha = 200;
    if (style_ == Style::Plain) return theme::kSurfaceRaised.withAlpha(pressed_ ? 255 : 0);
    const Rgba color = style_ == Style::Primary ? theme::kAccent : theme::kSurfaceRaised;
    return pressed_ ? color.withAlpha(kPressedAlpha) : color;
}

}  // namespace nightfile::ui
