#pragma once

#include <array>

#include "platform/shape_cache.h"
#include "platform/text_renderer.h"
#include "ui/canvas.h"

namespace vigil::platform {

// Draws the screens with SDL's 2D renderer.
class SdlCanvas final : public ui::Canvas {
public:
    SdlCanvas(SDL_Renderer* renderer, float unit) : renderer_(renderer), shapes_(renderer), text_(renderer, unit) {}

    void beginFrame(ui::Color background);
    void endFrame();

    void fill(const ui::Rect& rect, ui::Color color, float radius) override;
    void outline(const ui::Rect& rect, ui::Color color, float radius, float thickness) override;
    void text(ui::Font font, std::string_view text, ui::Point topLeft, ui::Color color) override { text_.draw(font, text, topLeft, color); }
    float textWidth(ui::Font font, std::string_view text) override { return text_.width(font, text); }
    float textHeight(ui::Font font) const override { return text_.height(font); }
    size_t fitLength(ui::Font font, std::string_view text, float width) override { return text_.fitLength(font, text, width); }
    void picture(const ui::PictureView& picture, const ui::Rect& rect) override;
    void setClip(const std::optional<ui::Rect>& clip) override;

private:
    void drawCorners(const SDL_FRect& target, ui::Color color, int radius, int thickness);

    SDL_Renderer* renderer_;
    ShapeCache shapes_;
    // One for gray and one for colored pictures: they come again and again in the same sizes.
    struct Uploaded {
        TextureHandle texture;
        media::Size size;
        uint64_t number = 0;
    };
    std::array<Uploaded, 2> pictures_;
    TextRenderer text_;
};

}  // namespace vigil::platform
