#pragma once

#include <algorithm>
#include <cstdint>

namespace vigil::ui {

struct Color {
    uint8_t r = 0, g = 0, b = 0, a = 255;

    constexpr Color withAlpha(float alpha) const { return {r, g, b, static_cast<uint8_t>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f)}; }
};

struct Point {
    float x = 0, y = 0;
};

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;

    float right() const { return x + w; }
    float bottom() const { return y + h; }
    Point center() const { return {x + w / 2, y + h / 2}; }
    bool contains(Point p) const { return p.x >= x && p.x < right() && p.y >= y && p.y < bottom(); }
    Rect inset(float dx, float dy) const { return {x + dx, y + dy, w - 2 * dx, h - 2 * dy}; }
    Rect movedBy(float dx, float dy) const { return {x + dx, y + dy, w, h}; }
    // A square of `side` in the middle.
    Rect centered(float side) const { return {x + (w - side) / 2, y + (h - side) / 2, side, side}; }
    Rect intersected(const Rect& o) const {
        const float left = std::max(x, o.x), top = std::max(y, o.y);
        return {left, top, std::max(0.0f, std::min(right(), o.right()) - left), std::max(0.0f, std::min(bottom(), o.bottom()) - top)};
    }

    // Cut a strip off one side and return it; the rest stays here.
    Rect cutTop(float height) {
        const Rect strip{x, y, w, height};
        y += height;
        h -= height;
        return strip;
    }
    Rect cutBottom(float height) {
        h -= height;
        return {x, bottom(), w, height};
    }
    Rect cutLeft(float width) {
        const Rect strip{x, y, width, h};
        x += width;
        w -= width;
        return strip;
    }
    Rect cutRight(float width) {
        w -= width;
        return {right(), y, width, h};
    }
};

}  // namespace vigil::ui
