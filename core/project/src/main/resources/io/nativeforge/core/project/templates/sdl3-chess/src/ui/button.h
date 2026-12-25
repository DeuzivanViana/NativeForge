#pragma once

#include <optional>
#include <string>

#include "ui/canvas.h"
#include "ui/pointer_event.h"

namespace nightfile::ui {

/// A tap target with an icon, a label or both. It is clicked when the finger goes down and up inside it.
class Button {
public:
    enum class Style { Plain, Raised, Primary, Danger };

    explicit Button(std::string label, Style style = Style::Raised) : label_(std::move(label)), style_(style) {}
    explicit Button(Icon icon, std::string label = "", Style style = Style::Plain)
        : icon_(icon), label_(std::move(label)), style_(style) {}

    void place(const Rect& bounds, float unit) {
        bounds_ = bounds;
        unit_ = unit;
    }
    void setIcon(Icon icon) { icon_ = icon; }
    void setEnabled(bool enabled) { enabled_ = enabled; }
    const Rect& bounds() const { return bounds_; }

    /// True when this event completes a click.
    bool onPointer(const PointerEvent& event);
    void draw(Canvas& canvas) const;

private:
    void drawLabelOnly(Canvas& canvas, Rgba color) const;
    void drawIconAboveLabel(Canvas& canvas, Rgba color) const;
    Rgba contentColor() const;
    Rgba backgroundColor() const;

    std::optional<Icon> icon_;
    std::string label_;
    Style style_;
    Rect bounds_;
    float unit_ = 1;
    bool enabled_ = true;
    bool pressed_ = false;
};

}  // namespace nightfile::ui
