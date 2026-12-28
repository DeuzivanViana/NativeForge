#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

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

// A small decoded picture in memory: four bytes for each pixel, red, green, blue and alpha. Without bytes, there is none.
struct Pixels {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;
};

class PictureLoader {
public:
    virtual ~PictureLoader() = default;
    // Null, and why in `status`, when the file cannot be decoded.
    virtual std::unique_ptr<Picture> load(const std::string& path, Status& status) = 0;

    // The middle of a picture as a square of `side` pixels with round corners. May be called from any thread.
    virtual Pixels decodeSquare(const std::string& path, int side, float radius) const = 0;
    // Null when it cannot be shown.
    virtual std::unique_ptr<Picture> upload(const Pixels& pixels) = 0;
};

}  // namespace inode::ui
