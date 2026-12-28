#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "ui/canvas.h"
#include "ui/input.h"
#include "ui/theme.h"
#include "ui/touch_map.h"

namespace inode::ui {

enum class Elide { End, Middle };  // Middle keeps the end of a name: its extension
enum class ButtonStyle { Plain, Primary, Danger };

// One frame in the making: draws the widgets the screens share, and notes what can be touched.
class Painter {
public:
    Painter(Canvas& canvas, TouchMap& touch, const Viewport& viewport, uint64_t now)
        : canvas_(canvas), touch_(touch), viewport_(viewport), now_(now) {}

    Canvas& canvas() { return canvas_; }
    TouchMap& touch() { return touch_; }
    const Viewport& viewport() const { return viewport_; }
    uint64_t now() const { return now_; }  // milliseconds
    float u(float units) const { return units * viewport_.unit; }

    // ---------------------------------------------------------------- shapes. Radii are in units.
    void fill(const Rect& rect, Color color, float radius = 0) { canvas_.fill(rect, color, u(radius)); }
    void outline(const Rect& rect, Color color, float radius = 0);
    void divider(float x, float y, float width);
    void icon(Icon icon, const Rect& rect, Color color, float side = size::icon) { canvas_.icon(icon, rect.centered(u(side)), color); }
    // `fraction` from 0 to 1; negative for a bar that only shows that something goes on.
    void progressBar(const Rect& rect, float fraction);
    void scrollBar(const Rect& area, float offset, float contentHeight);

    // ---------------------------------------------------------------- text
    float height(Font font) const { return canvas_.textHeight(font); }
    float width(Font font, std::string_view text) { return canvas_.textWidth(font, text); }
    // Shortened with "…" to `maxWidth`. Returns the width drawn.
    float label(Font font, std::string_view text, Point topLeft, Color color, float maxWidth, Elide elide = Elide::End);
    // The same, centred vertically in `rect` from its left edge.
    float labelLeft(const Rect& rect, Font font, std::string_view text, Color color, Elide elide = Elide::End);
    void labelCentered(const Rect& rect, Font font, std::string_view text, Color color);
    // Wrapped at spaces, or anywhere in long words such as paths. Returns the height.
    float paragraph(Font font, std::string_view text, Point topLeft, float maxWidth, Color color);
    float paragraphHeight(Font font, std::string_view text, float maxWidth);

    // ---------------------------------------------------------------- widgets
    void button(const Rect& rect, std::string_view label, ButtonStyle style, TouchMap::Action tap);
    float buttonWidth(std::string_view label) { return width(Font::Body, label) + u(32); }
    // Without an action it is drawn disabled.
    void iconButton(const Rect& rect, Icon icon, TouchMap::Action tap, Color color = color::text);
    // An icon over a small label, for bars.
    void toolButton(const Rect& rect, Icon icon, std::string_view label, Color color, TouchMap::Action tap);

private:
    template <typename EachLine>
    float wrap(Font font, std::string_view text, float maxWidth, EachLine eachLine);
    std::string shortened(Font font, std::string_view text, float maxWidth, Elide elide);

    Canvas& canvas_;
    TouchMap& touch_;
    const Viewport& viewport_;
    uint64_t now_;
};

// Keeps drawing inside a rectangle while it lives.
class ClipScope {
public:
    ClipScope(Painter& painter, const Rect& rect) : canvas_(painter.canvas()) { canvas_.setClip(rect); }
    ~ClipScope() { canvas_.setClip(std::nullopt); }
    ClipScope(const ClipScope&) = delete;
    ClipScope& operator=(const ClipScope&) = delete;

private:
    Canvas& canvas_;
};

// How far something that slides or fades in has come, from 0 to 1. Starts with the first frame that asks.
class Entrance {
public:
    float progress(uint64_t now);
    bool done() const { return done_; }

private:
    uint64_t start_ = 0;
    bool done_ = false;
};

}  // namespace inode::ui
