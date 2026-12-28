#include "ui/painter.h"

#include <algorithm>
#include <cmath>

#include "base/utf8.h"

namespace inode::ui {
namespace {

constexpr float kLineHeight = 1.18f;
constexpr int kKeptTail = 9;  // characters kept at the end of a name shortened in the middle
constexpr float kMostTail = 0.6f;
constexpr float kEntranceMs = 170;
constexpr uint64_t kSweepMs = 1200;
constexpr float kSweepWidth = 0.28f;

}  // namespace

void Painter::outline(const Rect& rect, Color color, float radius) {
    canvas_.outline(rect, color, u(radius), std::max(1.0f, std::round(u(0.8f))));
}

void Painter::divider(float x, float y, float width) { fill({x, y, width, std::max(1.0f, std::round(u(0.5f)))}, color::line); }

void Painter::progressBar(const Rect& rect, float fraction) {
    const float radius = rect.h / viewport_.unit / 2;
    fill(rect, color::line, radius);
    if (fraction >= 0) {
        const float filled = rect.w * std::min(fraction, 1.0f);
        // Narrower than its own rounding it would lose its shape.
        if (filled > 0) fill({rect.x, rect.y, std::max(filled, rect.h), rect.h}, color::accent, radius);
        return;
    }
    const float at = static_cast<float>(now_ % kSweepMs) / static_cast<float>(kSweepMs);
    fill({rect.x + rect.w * (1 - kSweepWidth) * at, rect.y, rect.w * kSweepWidth, rect.h}, color::accent, radius);
}

void Painter::scrollBar(const Rect& area, float offset, float contentHeight) {
    if (contentHeight <= area.h) return;
    const float length = std::max(u(28), area.h * area.h / contentHeight);
    const float y = area.y + (area.h - length) * offset / (contentHeight - area.h);
    fill({area.right() - u(4), y, u(3), length}, color::faint, 1.5f);
}

// ---------------------------------------------------------------- text

std::string Painter::shortened(Font font, std::string_view text, float maxWidth, Elide elide) {
    static constexpr std::string_view kEllipsis = "\u2026";
    const float dots = width(font, kEllipsis);
    if (elide == Elide::Middle) {
        size_t tail = text.size();
        for (int i = 0; tail > 0 && i < kKeptTail; i++) tail = utf8Start(text, tail - 1);
        const float tailWidth = width(font, text.substr(tail));
        if (dots + tailWidth < maxWidth * kMostTail) {
            const std::string_view head = text.substr(0, tail);
            const size_t fits = canvas_.fitLength(font, head, maxWidth - dots - tailWidth);
            return std::string(head.substr(0, fits)).append(kEllipsis).append(text.substr(tail));
        }
    }
    return std::string(text.substr(0, canvas_.fitLength(font, text, maxWidth - dots))).append(kEllipsis);
}

float Painter::label(Font font, std::string_view text, Point topLeft, Color color, float maxWidth, Elide elide) {
    if (text.empty() || maxWidth <= 0) return 0;
    const float wanted = width(font, text);
    if (wanted <= maxWidth) {
        canvas_.text(font, text, topLeft, color);
        return wanted;
    }
    const std::string shown = shortened(font, text, maxWidth, elide);
    canvas_.text(font, shown, topLeft, color);
    return width(font, shown);
}

float Painter::labelLeft(const Rect& rect, Font font, std::string_view text, Color color, Elide elide) {
    return label(font, text, {rect.x, rect.y + (rect.h - height(font)) / 2}, color, rect.w, elide);
}

void Painter::labelCentered(const Rect& rect, Font font, std::string_view text, Color color) {
    const float shown = std::min(width(font, text), rect.w);
    label(font, text, {rect.x + (rect.w - shown) / 2, rect.y + (rect.h - height(font)) / 2}, color, rect.w + 1);
}

template <typename EachLine>
float Painter::wrap(Font font, std::string_view text, float maxWidth, EachLine eachLine) {
    const float lineHeight = height(font) * kLineHeight;
    float y = 0;
    for (;;) {
        const size_t newline = text.find('\n');
        std::string_view line = text.substr(0, newline);
        do {
            size_t fits = std::min(std::max<size_t>(canvas_.fitLength(font, line, maxWidth), 1), line.size());
            if (fits < line.size()) {
                const size_t space = line.substr(0, fits + 1).find_last_of(' ');
                if (space != std::string_view::npos && space > 0) fits = space + 1;
            }
            eachLine(line.substr(0, fits), y);
            y += lineHeight;
            line.remove_prefix(fits);
        } while (!line.empty());
        if (newline == std::string_view::npos) return y;
        text.remove_prefix(newline + 1);
    }
}

float Painter::paragraph(Font font, std::string_view text, Point topLeft, float maxWidth, Color color) {
    return wrap(font, text, maxWidth, [&](std::string_view line, float y) { canvas_.text(font, line, {topLeft.x, topLeft.y + y}, color); });
}

float Painter::paragraphHeight(Font font, std::string_view text, float maxWidth) {
    return wrap(font, text, maxWidth, [](std::string_view, float) {});
}

// ---------------------------------------------------------------- widgets

void Painter::button(const Rect& rect, std::string_view label, ButtonStyle style, TouchMap::Action tap) {
    const float round = rect.h / viewport_.unit / 2;
    const bool primary = style == ButtonStyle::Primary;
    const Color ink = !tap ? color::faint : primary ? color::background : style == ButtonStyle::Danger ? color::danger : color::text;
    if (primary && tap) {
        fill(rect, color::accent, round);
    } else {
        fill(rect, color::surface, round);
        outline(rect, color::line, round);
    }
    labelCentered(rect.inset(u(8), 0), Font::Body, label, ink);
    if (tap) touch_.onTap(rect, std::move(tap));
}

void Painter::iconButton(const Rect& rect, Icon which, TouchMap::Action tap, Color color) {
    icon(which, rect, tap ? color : color::faint);
    if (tap) touch_.onTap(rect, std::move(tap));
}

void Painter::toolButton(const Rect& rect, Icon which, std::string_view label, Color color, TouchMap::Action tap) {
    const float gap = u(3), total = u(size::icon) + gap + height(Font::Small);
    const float top = rect.y + (rect.h - total) / 2;
    icon(which, {rect.x, top, rect.w, u(size::icon)}, color);
    labelCentered({rect.x, top + u(size::icon) + gap, rect.w, height(Font::Small)}, Font::Small, label, color);
    touch_.onTap(rect, std::move(tap));
}

float Entrance::progress(uint64_t now) {
    if (done_) return 1;
    if (start_ == 0) start_ = now;
    const float t = static_cast<float>(now - start_) / kEntranceMs;
    if (t >= 1) {
        done_ = true;
        return 1;
    }
    const float left = 1 - t;
    return 1 - left * left * left;  // fast at first, then settles
}

}  // namespace inode::ui
