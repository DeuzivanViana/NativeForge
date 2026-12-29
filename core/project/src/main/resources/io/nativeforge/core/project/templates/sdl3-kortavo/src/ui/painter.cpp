#include "ui/painter.h"

#include <cmath>
#include <cstdio>
#include <memory>

namespace kortavo::ui {
namespace {

constexpr float kFriction = 3.6f, kSlowest = 12;  // of a list that was thrown, in units per second
constexpr float kStick = 0.025f;                  // how near its neutral value a slider sticks, of its range

}  // namespace

// ---------------------------------------------------------------- clip and touch

Painter::Clipped::Clipped(Painter& painter, const Rect& rect) : painter_(painter), before_(painter.clip_) {
    painter_.clip_ = before_ ? before_->intersected(rect) : rect;
    painter_.canvas.setClip(painter_.clip_);
}

Painter::Clipped::~Clipped() {
    painter_.clip_ = before_;
    painter_.canvas.setClip(before_);
}

Rect Painter::touchable(const Rect& rect) const { return clip_ ? rect.intersected(*clip_) : rect; }

bool Painter::visible(const Rect& rect) const {
    const Rect seen = touchable(rect);
    return seen.w > 0 && seen.h > 0;
}

void Painter::onTap(const Rect& rect, Action action) { touch.onTap(touchable(rect), std::move(action)); }
void Painter::onTouch(const Rect& rect, std::function<void(Point)> action) { touch.onTouch(touchable(rect), std::move(action)); }
void Painter::onDrag(const Rect& rect, Drag drag, Axis axis) { touch.onDrag(touchable(rect), std::move(drag), axis); }
void Painter::onHold(const Rect& rect, Drag drag) { touch.onHold(touchable(rect), std::move(drag)); }

void Painter::scroll(const Rect& rect, Scroll& scroll, float length, Axis axis) {
    const bool across = axis == Axis::Across;
    const float most = std::max(0.0f, length - (across ? rect.w : rect.h));
    if (scroll.velocity != 0) {
        scroll.at += scroll.velocity * elapsed;
        scroll.velocity *= std::exp(-kFriction * elapsed);
        if (std::abs(scroll.velocity) < u(kSlowest) || scroll.at < 0 || scroll.at > most) scroll.velocity = 0;
        else keepMoving();
    }
    scroll.at = std::clamp(scroll.at, 0.0f, most);
    if (most == 0) return;
    onDrag(rect,
           {.begin = [&scroll](Point) {
                scroll.start = scroll.at;
                scroll.velocity = 0;
            },
            .move = [&scroll, across](Point, Point delta) { scroll.at = scroll.start - (across ? delta.x : delta.y); },
            .end = [&scroll, across](Point velocity) { scroll.velocity = -(across ? velocity.x : velocity.y); }},
           axis);
}

// ---------------------------------------------------------------- parts

void Painter::label(const Rect& rect, std::string_view text, Font font, Color color, Side side) {
    if (rect.w <= 0) return;
    std::string shortened;
    float width = canvas.textWidth(font, text);
    if (width > rect.w + 1) {
        shortened = std::string(text.substr(0, canvas.fitLength(font, text, rect.w - canvas.textWidth(font, "…")))) + "…";
        text = shortened;
        width = canvas.textWidth(font, text);
    }
    const float x = side == Side::Left ? rect.x : side == Side::Center ? rect.x + (rect.w - width) / 2 : rect.right() - width;
    canvas.text(font, text, {x, rect.y + (rect.h - canvas.textHeight(font)) / 2}, color);
}

float Painter::paragraph(const Rect& rect, std::string_view text, Font font, Color color, bool draw) {
    const float lineHeight = canvas.textHeight(font) * 1.15f;
    float y = rect.y;
    while (!text.empty()) {
        const size_t lineEnd = std::min(text.find('\n'), text.size());
        size_t fits = canvas.fitLength(font, text.substr(0, lineEnd), rect.w);
        if (fits < lineEnd) {
            const size_t space = text.substr(0, fits + 1).rfind(' ');
            if (space != std::string_view::npos && space > 0) fits = space;
            fits = std::max<size_t>(fits, 1);
        }
        if (draw) canvas.text(font, text.substr(0, fits), {rect.x, y}, color);
        y += lineHeight;
        text.remove_prefix(fits);
        if (!text.empty() && (text.front() == ' ' || text.front() == '\n')) text.remove_prefix(1);
    }
    return y - rect.y;
}

void Painter::icon(const Rect& box, Icon icon, Color color, float units) { canvas.icon(icon, box.centered(u(units)), color); }

void Painter::iconButton(const Rect& rect, Icon what, Action action, Color color, bool enabled) {
    icon(rect, what, enabled ? color : color::faint);
    if (enabled) onTap(rect, std::move(action));
}

void Painter::button(const Rect& rect, std::string_view text, Action action, ButtonStyle style, std::optional<Icon> what) {
    const Color back = style == ButtonStyle::Accent ? color::accent : color::raised;
    const Color front = style == ButtonStyle::Danger ? color::danger : style == ButtonStyle::Accent ? color::onAccent : color::text;
    canvas.fill(rect, back, u(radius::medium));
    Rect inner = rect.inset(u(8), 0);
    if (what) {
        const float width = std::min(canvas.textWidth(Font::Body, text) + u(size::icon + 8), inner.w);
        inner = {rect.x + (rect.w - width) / 2, rect.y, width, rect.h};
        icon(inner.cutLeft(u(size::icon)), *what, front);
        inner.cutLeft(u(8));
    }
    label(inner, text, Font::Body, front, what ? Side::Left : Side::Center);
    onTap(rect, std::move(action));
}

void Painter::chip(const Rect& rect, std::string_view text, bool on, Action action) {
    canvas.fill(rect, on ? color::accent : color::raised, rect.h / 2);
    label(rect, text, Font::Body, on ? color::onAccent : color::text, Side::Center);
    onTap(rect, std::move(action));
}

void Painter::chips(const Rect& rect, std::span<const std::string_view> labels, int current, Scroll& state, const std::function<void(int)>& pick) {
    float length = -u(8);
    for (const std::string_view text : labels) length += chipWidth(text) + u(8);
    const Clipped clipped = clip(rect);
    scroll(rect, state, length, Axis::Across);
    float x = rect.x - state.at;
    for (size_t i = 0; i < labels.size(); i++) {
        const Rect place{x, rect.y, chipWidth(labels[i]), rect.h};
        if (visible(place)) chip(place, labels[i], static_cast<int>(i) == current, [pick, i] { pick(static_cast<int>(i)); });
        x += place.w + u(8);
    }
}

void Painter::toggle(const Rect& rect, std::string_view text, bool on, Action action) {
    Rect rest = rect;
    const Rect box = rest.cutRight(u(40)).inset(0, (rect.h - u(23)) / 2);
    label(rest, text);
    canvas.fill(box, on ? color::accent : color::line, box.h / 2);
    const float side = box.h - u(5);
    canvas.fill({on ? box.right() - side - u(2.5f) : box.x + u(2.5f), box.y + u(2.5f), side, side}, on ? color::onAccent : color::onPicture, side / 2);
    onTap(rect, std::move(action));
}

void Painter::slider(const Rect& rect, std::string_view text, float value, const SliderRange& range, std::string_view shown, std::function<void(float)> change, Action done) {
    Rect rest = rect;
    label(rest.cutLeft(u(84)), text, Font::Body, color::muted);
    label(rest.cutRight(u(48)), shown, Font::Body, color::text, Side::Right);
    const Rect line = rest.inset(u(10), (rect.h - u(3)) / 2);
    const float length = range.to - range.from;
    const auto placeOf = [&](float v) { return line.x + line.w * std::clamp((v - range.from) / length, 0.0f, 1.0f); };
    const float at = placeOf(value), neutral = placeOf(range.neutral);
    canvas.fill(line, color::line, line.h / 2);
    canvas.fill({std::min(at, neutral), line.y, std::abs(at - neutral), line.h}, color::accent, line.h / 2);
    const float knob = u(16);
    canvas.fill({at - knob / 2, rect.center().y - knob / 2, knob, knob}, color::bright, knob / 2);

    const auto settle = [range, length](float v) { return std::abs(v - range.neutral) < length * kStick ? range.neutral : std::clamp(v, range.from, range.to); };
    onTouch({line.x - knob, rect.y, line.w + 2 * knob, rect.h}, [=](Point where) {
        change(settle(range.from + (where.x - line.x) / line.w * length));
        done();
    });
    onDrag({line.x - knob, rect.y, line.w + 2 * knob, rect.h},
           {.begin = {}, .move = [=](Point, Point delta) { change(settle(value + delta.x / line.w * length)); }, .end = [done](Point) { done(); }}, Axis::Across);
}

std::string percent(float value, bool sign) {
    char text[16];
    std::snprintf(text, sizeof text, sign && std::lround(value * 100) != 0 ? "%+ld%%" : "%ld%%", std::lround(value * 100));
    return text;
}

}  // namespace kortavo::ui
