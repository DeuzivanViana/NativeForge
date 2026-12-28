// A small immediate-mode toolkit. A screen is drawn from top to bottom on every frame, and each control says at once
// whether it was tapped:
//
//     if (gui.button("Pair an ESP32")) ...
//
// So there are no widgets to keep in step with the program: what is on the screen is always what is true now.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "ui/canvas.h"
#include "ui/geometry.h"

namespace vigil::ui {

enum class PointerAction { Down, Move, Up, Cancel };

// The screen in pixels, the part without status bar and camera cutouts, and how many pixels a layout unit has.
struct Viewport {
    Rect screen, safe;
    float unit = 1;
};

class Gui {
public:
    enum class Style { Normal, Primary, Danger };

    void onPointer(PointerAction action, Point at, int64_t now);
    void onWheel(Point at, float steps);

    // A frame: begin, any number of columns, end.
    void begin(Canvas& canvas, const Viewport& viewport, int64_t now);
    void end();

    // Lays out what follows below each other in `area`, scrolling when it is higher. `name` keeps the position.
    void beginColumn(const std::string& name, const Rect& area);
    void endColumn();

    // The next strip of the column, in layout units.
    Rect next(float height);
    void gap(float height = 12) { y_ += px(height); }

    void heading(std::string_view text);
    void paragraph(std::string_view text, Color color, Font font = Font::Body);
    void fact(std::string_view name, std::string_view value);
    bool button(std::string_view label, Style style = Style::Normal);
    // True when it was tapped; the caller changes the value.
    bool toggle(std::string_view label, bool on);
    // The one that was tapped, if any.
    std::optional<int> choice(std::span<const std::string_view> options, int chosen);

    // For drawing by hand.
    Canvas& canvas() { return *canvas_; }
    float px(float units) const { return units * viewport_.unit; }
    const Viewport& viewport() const { return viewport_; }
    int64_t now() const { return now_; }
    bool tapped(const Rect& rect);
    bool pressed(const Rect& rect) const { return down_ && !dragging_ && visible(pressedAt_) && rect.contains(pressedAt_); }
    bool buttonIn(const Rect& rect, std::string_view label, Style style = Style::Normal);
    void textIn(const Rect& rect, std::string_view text, Font font, Color color, float align = 0);

private:
    struct Scroll {
        float offset = 0, speed = 0;  // pixels, and pixels per second
        Rect area;
    };

    bool visible(Point point) const { return !clip_ || clip_->contains(point); }
    void slide(Scroll& scroll, float height);

    Canvas* canvas_ = nullptr;
    Viewport viewport_;
    int64_t now_ = 0, before_ = 0;

    // The finger.
    bool down_ = false, dragging_ = false;
    Point pressedAt_, last_;
    int64_t lastMove_ = 0;
    std::optional<Point> tap_;
    std::string dragged_;  // the column that moves with it

    // The column being laid out.
    std::map<std::string, Scroll> scrolls_;
    std::string column_;
    std::optional<Rect> clip_;
    Rect content_;
    float y_ = 0, top_ = 0;
};

}  // namespace vigil::ui
