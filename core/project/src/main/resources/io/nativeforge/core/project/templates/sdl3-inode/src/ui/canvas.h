#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "base/status.h"
#include "ui/geometry.h"
#include "ui/icon.h"

namespace inode::ui {

enum class Font { Small, Body, Title };

// What the screens draw on, in pixels. platform/ implements it with SDL.
class Canvas {
public:
    virtual ~Canvas() = default;

    virtual void fill(const Rect& rect, Color color, float radius) = 0;
    virtual void outline(const Rect& rect, Color color, float radius, float thickness) = 0;
    virtual void icon(Icon icon, const Rect& rect, Color color) = 0;
    virtual void text(Font font, std::string_view text, Point topLeft, Color color) = 0;
    virtual float textWidth(Font font, std::string_view text) = 0;
    virtual float textHeight(Font font) const = 0;
    // How many bytes of `text` fit in `width`, in whole characters.
    virtual size_t fitLength(Font font, std::string_view text, float width) = 0;
    // Nothing is drawn outside `clip`; without one, everything is.
    virtual void setClip(const std::optional<Rect>& clip) = 0;
};

// A decoded picture, ready to draw.
class Picture {
public:
    virtual ~Picture() = default;
    virtual void draw(const Rect& rect, bool smooth) const = 0;

    int width = 0, height = 0;  // of the file; what is kept in memory may be smaller
};

class PictureLoader {
public:
    virtual ~PictureLoader() = default;
    // Null, and why in `status`, when the file cannot be decoded.
    virtual std::unique_ptr<Picture> load(const std::string& path, Status& status) = 0;
};

}  // namespace inode::ui
