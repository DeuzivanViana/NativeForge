#include "ui/gui.h"

#include <algorithm>
#include <cmath>

#include "ui/theme.h"

namespace vigil::ui {
namespace {

constexpr float kSlop = 9, kWheelStep = 56;  // layout units
constexpr float kFriction = 3.5f, kSlowest = 12;

}  // namespace

void Gui::onPointer(PointerAction action, Point at, int64_t now) {
    switch (action) {
        case PointerAction::Down:
            down_ = true;
            dragging_ = false;
            pressedAt_ = last_ = at;
            lastMove_ = now;
            dragged_.clear();
            for (auto& [name, scroll] : scrolls_) {
                scroll.speed = 0;
                if (scroll.area.contains(at)) dragged_ = name;
            }
            break;
        case PointerAction::Move: {
            if (!down_) return;
            if (std::hypot(at.x - pressedAt_.x, at.y - pressedAt_.y) > px(kSlop)) dragging_ = true;
            const auto scroll = scrolls_.find(dragged_);
            if (dragging_ && scroll != scrolls_.end()) {
                const float moved = last_.y - at.y;
                const auto seconds = static_cast<float>(std::max<int64_t>(now - lastMove_, 1)) / 1000;
                scroll->second.offset += moved;
                scroll->second.speed = scroll->second.speed * 0.5f + moved / seconds * 0.5f;
            }
            last_ = at;
            lastMove_ = now;
            break;
        }
        case PointerAction::Up:
            if (down_ && !dragging_) tap_ = at;
            down_ = false;
            break;
        case PointerAction::Cancel: down_ = false; break;
    }
}

void Gui::onWheel(Point at, float steps) {
    for (auto& [name, scroll] : scrolls_) {
        if (scroll.area.contains(at)) scroll.offset -= steps * px(kWheelStep);
    }
}

void Gui::begin(Canvas& canvas, const Viewport& viewport, int64_t now) {
    canvas_ = &canvas;
    viewport_ = viewport;
    before_ = now_ == 0 ? now : now_;
    now_ = now;
    clip_.reset();
    // Only columns that are still drawn can be moved.
    for (auto& [name, scroll] : scrolls_) scroll.area = {};
}

void Gui::end() { tap_.reset(); }

void Gui::beginColumn(const std::string& name, const Rect& area) {
    Scroll& scroll = scrolls_[name];
    scroll.area = area;
    column_ = name;
    const float width = std::min(area.w - 2 * px(size::gutter), px(size::widest));
    content_ = {area.x + (area.w - width) / 2, area.y, width, area.h};
    top_ = area.y - std::round(scroll.offset);
    y_ = top_;
    clip_ = area;
    canvas_->setClip(area);
}

void Gui::endColumn() {
    slide(scrolls_[column_], y_ - top_);
    clip_.reset();
    canvas_->setClip(std::nullopt);
}

void Gui::slide(Scroll& scroll, float height) {
    if (!(down_ && dragged_ == column_)) {
        const float seconds = static_cast<float>(std::min<int64_t>(now_ - before_, 100)) / 1000;
        scroll.offset += scroll.speed * seconds;
        scroll.speed *= std::exp(-kFriction * seconds);
        if (std::abs(scroll.speed) < px(kSlowest)) scroll.speed = 0;
    }
    scroll.offset = std::clamp(scroll.offset, 0.0f, std::max(height - scroll.area.h, 0.0f));
}

Rect Gui::next(float height) {
    const Rect strip{content_.x, y_, content_.w, px(height)};
    y_ += strip.h;
    return strip;
}

bool Gui::tapped(const Rect& rect) {
    if (!tap_ || !rect.contains(*tap_) || !visible(*tap_)) return false;
    tap_.reset();  // one tap, one control
    return true;
}

void Gui::textIn(const Rect& rect, std::string_view text, Font font, Color color, float align) {
    size_t fits = canvas_->fitLength(font, text, rect.w);
    std::string shown(text);
    if (fits < text.size()) {
        fits = canvas_->fitLength(font, text, rect.w - canvas_->textWidth(font, "…"));
        shown = std::string(text.substr(0, fits)) + "…";
    }
    const float left = rect.x + (rect.w - canvas_->textWidth(font, shown)) * align;
    canvas_->text(font, shown, {left, rect.y + (rect.h - canvas_->textHeight(font)) / 2}, color);
}

void Gui::heading(std::string_view text) { textIn(next(34), text, Font::Title, color::text); }

void Gui::paragraph(std::string_view text, Color color, Font font) {
    const float height = canvas_->textHeight(font) * 1.12f;
    while (!text.empty()) {
        size_t length = canvas_->fitLength(font, text, content_.w);
        if (length < text.size()) {
            // Between words, or after a colon in an address or a fingerprint.
            const size_t space = text.rfind(' ', length), colon = text.substr(0, length).rfind(':');
            if (space != std::string_view::npos && space > 0) length = space;
            else if (colon != std::string_view::npos && colon > 0) length = colon + 1;
        }
        length = std::max<size_t>(length, 1);
        canvas_->text(font, text.substr(0, length), {content_.x, y_}, color);
        y_ += height;
        text.remove_prefix(length);
        while (text.starts_with(' ')) text.remove_prefix(1);
    }
    gap(4);
}

void Gui::fact(std::string_view name, std::string_view value) {
    Rect row = next(27);
    const float width = canvas_->textWidth(Font::Body, name) + px(size::gap);
    textIn(row.cutLeft(width), name, Font::Body, color::muted);
    textIn(row, value, Font::Body, color::text, 1);
}

bool Gui::button(std::string_view label, Style style) {
    const Rect rect = next(size::control);
    gap(size::small);
    return buttonIn(rect, label, style);
}

bool Gui::buttonIn(const Rect& rect, std::string_view label, Style style) {
    const bool primary = style == Style::Primary;
    canvas_->fill(rect, pressed(rect) ? color::faint : primary ? color::text : color::raised, px(size::radius));
    textIn(rect.inset(px(size::small), 0), label, Font::Body, primary ? color::ground : style == Style::Danger ? color::problem : color::text, 0.5f);
    return tapped(rect);
}

bool Gui::toggle(std::string_view label, bool on) {
    constexpr float kWidth = 44, kHeight = 25, kKnob = 19;
    const Rect row = next(size::control);
    Rect left = row;
    const Rect right = left.cutRight(px(kWidth));
    textIn(left, label, Font::Body, color::text);
    const Rect track{right.x, right.center().y - px(kHeight) / 2, px(kWidth), px(kHeight)};
    canvas_->fill(track, on ? color::good : color::line, track.h / 2);
    const float margin = (track.h - px(kKnob)) / 2;
    const Rect knob{on ? track.right() - margin - px(kKnob) : track.x + margin, track.y + margin, px(kKnob), px(kKnob)};
    canvas_->fill(knob, color::text, knob.h / 2);
    return tapped(row);
}

std::optional<int> Gui::choice(std::span<const std::string_view> options, int chosen) {
    constexpr float kMargin = 3;
    const Rect track = next(size::control);
    gap(size::small);
    canvas_->fill(track, color::raised, px(size::radius));
    std::optional<int> result;
    Rect rest = track.inset(px(kMargin), px(kMargin));
    const float width = rest.w / static_cast<float>(options.size());
    for (size_t i = 0; i < options.size(); i++) {
        const Rect part = rest.cutLeft(width);
        const bool isChosen = static_cast<int>(i) == chosen;
        if (isChosen) canvas_->fill(part, color::ground, px(size::radius - kMargin));
        textIn(part.inset(px(4), 0), options[i], Font::Body, isChosen ? color::text : color::muted, 0.5f);
        if (tapped(part)) result = static_cast<int>(i);
    }
    return result;
}

}  // namespace vigil::ui
