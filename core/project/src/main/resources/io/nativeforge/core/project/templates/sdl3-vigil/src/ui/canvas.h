// What the screens draw on, in pixels. platform/ implements it with SDL.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "media/picture.h"
#include "ui/geometry.h"

namespace vigil::ui {

enum class Font { Small, Body, Title, Large, Code };
constexpr int kFonts = 5;

// Pixels of a camera picture, gray or red, green and blue. The same `number` means that they did not change.
struct PictureView {
    media::Size size;
    const uint8_t* pixels = nullptr;
    int channels = 3;
    uint64_t number = 0;
};

class Canvas {
public:
    virtual ~Canvas() = default;

    virtual void fill(const Rect& rect, Color color, float radius) = 0;
    virtual void outline(const Rect& rect, Color color, float radius, float thickness) = 0;
    virtual void text(Font font, std::string_view text, Point topLeft, Color color) = 0;
    virtual float textWidth(Font font, std::string_view text) = 0;
    virtual float textHeight(Font font) const = 0;
    // How many bytes of `text` fit in `width`, in whole characters.
    virtual size_t fitLength(Font font, std::string_view text, float width) = 0;
    virtual void picture(const PictureView& picture, const Rect& rect) = 0;
    // Nothing is drawn outside `clip`; without one, everything is.
    virtual void setClip(const std::optional<Rect>& clip) = 0;
};

}  // namespace vigil::ui
