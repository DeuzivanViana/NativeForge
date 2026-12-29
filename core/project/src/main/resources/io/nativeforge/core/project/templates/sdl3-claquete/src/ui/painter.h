#pragma once

#include <functional>
#include <span>
#include <string>
#include <string_view>

#include "ui/canvas.h"
#include "ui/theme.h"
#include "ui/touch_map.h"

namespace claquete::ui {

// A place that is longer than its window. Whoever shows it keeps this between frames.
struct Scroll {
    float at = 0, velocity = 0;
    float start = 0;  // when the finger came down
};

enum class Side { Left, Center, Right };
enum class ButtonStyle { Accent, Plain, Danger };

struct SliderRange {
    float from = 0, to = 1;
    float neutral = 0;  // where it sticks a little, and where the filled part begins
};

// Draws the parts all screens are made of and notes in the touch map what they do. Lives for one frame. Rects are in
// pixels; u() turns layout units into pixels.
class Painter {
public:
    using Action = std::function<void()>;

    Painter(Canvas& canvas, TouchMap& touch, const Viewport& view, double seconds, float elapsed) : canvas(canvas), touch(touch), view(view), seconds(seconds), elapsed(elapsed) {}

    Canvas& canvas;
    TouchMap& touch;
    const Viewport& view;
    const double seconds;  // since the program began, for what moves
    const float elapsed;   // since the last frame

    float u(float units) const { return units * view.unit; }
    // Something is still moving, so another frame must follow at once.
    void keepMoving() { nextFrame_ = 0; }
    // Something will look different after so many seconds, though nobody touches the screen.
    void lookAgainIn(float seconds) { nextFrame_ = std::min(nextFrame_, seconds); }
    float nextFrame() const { return nextFrame_; }

    // Until the returned object goes, nothing is drawn or touched outside of `rect`.
    class Clipped {
    public:
        Clipped(Painter& painter, const Rect& rect);
        ~Clipped();
        Clipped(const Clipped&) = delete;
        Clipped& operator=(const Clipped&) = delete;

    private:
        Painter& painter_;
        std::optional<Rect> before_;
    };
    [[nodiscard]] Clipped clip(const Rect& rect) { return Clipped(*this, rect); }
    bool visible(const Rect& rect) const;

    // ---------------------------------------------------------------- touch, inside of the clip
    void onTap(const Rect& rect, Action action);
    void onTouch(const Rect& rect, std::function<void(Point)> action);
    void onDrag(const Rect& rect, Drag drag, Axis axis = Axis::Any);
    void onHold(const Rect& rect, Drag drag);
    // A place that scrolls by touch: moves `scroll` along and keeps it within `length`, the size of what is inside.
    void scroll(const Rect& rect, Scroll& scroll, float length, Axis axis);

    // ---------------------------------------------------------------- parts
    // One line, in the middle of the height, cut with "…" when it is too long.
    void label(const Rect& rect, std::string_view text, Font font = Font::Body, Color color = color::text, Side side = Side::Left);
    // Many lines, broken at spaces. Returns the height; draws nothing without `draw`.
    float paragraph(const Rect& rect, std::string_view text, Font font, Color color, bool draw = true);
    void icon(const Rect& box, Icon icon, Color color = color::text, float units = size::icon);

    void iconButton(const Rect& rect, Icon icon, Action action, Color color = color::text, bool enabled = true);
    void button(const Rect& rect, std::string_view text, Action action, ButtonStyle style = ButtonStyle::Plain, std::optional<Icon> icon = std::nullopt);
    // A rounded word that is on or off.
    void chip(const Rect& rect, std::string_view text, bool on, Action action);
    float chipWidth(std::string_view text) { return canvas.textWidth(Font::Body, text) + u(24); }
    // A row of chips that scrolls sideways. `pick` gets the number of one.
    void chips(const Rect& rect, std::span<const std::string_view> labels, int current, Scroll& scroll, const std::function<void(int)>& pick);
    void toggle(const Rect& rect, std::string_view text, bool on, Action action);
    // Label, line and value. `change` gets every new value, `done` comes when the finger leaves.
    void slider(const Rect& rect, std::string_view text, float value, const SliderRange& range, std::string_view shown, std::function<void(float)> change, Action done);

private:
    Rect touchable(const Rect& rect) const;

    std::optional<Rect> clip_;
    float nextFrame_ = 1;
};

// "35%", with a sign when `sign` and it is not 0.
std::string percent(float value, bool sign = false);

}  // namespace claquete::ui
