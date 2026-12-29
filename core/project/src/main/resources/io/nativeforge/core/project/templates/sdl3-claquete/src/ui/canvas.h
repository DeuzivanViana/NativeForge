#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <string_view>

#include "base/color.h"
#include "base/pixels.h"
#include "ui/geometry.h"
#include "ui/icon.h"

namespace claquete::ui {

enum class Font { Small, Body, Title };

// What the screens draw on, in pixels. platform/ implements it with OpenGL, and the tests write down what is drawn.
class Canvas {
public:
    virtual ~Canvas() = default;

    virtual void fill(const Rect& rect, Color color, float radius) = 0;
    virtual void outline(const Rect& rect, Color color, float radius, float thickness) = 0;
    // A line of any direction, with round ends.
    virtual void line(Point from, Point to, Color color, float thickness) = 0;
    virtual void icon(Icon icon, const Rect& rect, Color color) = 0;

    virtual void text(Font font, std::string_view text, Point topLeft, Color color) = 0;
    virtual float textWidth(Font font, std::string_view text) = 0;
    virtual float textHeight(Font font) const = 0;
    // How many bytes of `text` fit in `width`, in whole characters.
    virtual size_t fitLength(Font font, std::string_view text, float width) = 0;

    // The middle of a picture, as large as fills `rect`.
    virtual void picture(const std::shared_ptr<const Pixels>& pixels, const Rect& rect, float radius) = 0;
    // The movie, from the texture of a render::FramePainter.
    virtual void movie(unsigned texture, const Rect& rect) = 0;

    // Nothing is drawn outside `clip`; without one, everything is.
    virtual void setClip(const std::optional<Rect>& clip) = 0;
};

}  // namespace claquete::ui
