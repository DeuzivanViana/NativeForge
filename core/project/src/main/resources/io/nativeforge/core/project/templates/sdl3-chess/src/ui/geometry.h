#pragma once

namespace nightfile::ui {

struct Point {
    float x = 0;
    float y = 0;
};

struct Rect {
    float x = 0;
    float y = 0;
    float width = 0;
    float height = 0;

    float right() const { return x + width; }
    float bottom() const { return y + height; }
    Point center() const { return {x + width / 2, y + height / 2}; }

    bool contains(Point point) const {
        return point.x >= x && point.x < right() && point.y >= y && point.y < bottom();
    }

    Rect inset(float margin) const { return {x + margin, y + margin, width - 2 * margin, height - 2 * margin}; }

    // Each of these cuts a strip off this rectangle and returns it, which makes layouts read top to bottom.
    Rect takeTop(float amount) {
        const Rect strip{x, y, width, amount};
        y += amount;
        height -= amount;
        return strip;
    }
    Rect takeBottom(float amount) {
        height -= amount;
        return {x, bottom(), width, amount};
    }
    Rect takeLeft(float amount) {
        const Rect strip{x, y, amount, height};
        x += amount;
        width -= amount;
        return strip;
    }
    Rect takeRight(float amount) {
        width -= amount;
        return {right(), y, amount, height};
    }

    static Rect squareAround(Point center, float side) { return {center.x - side / 2, center.y - side / 2, side, side}; }
};

}  // namespace nightfile::ui
