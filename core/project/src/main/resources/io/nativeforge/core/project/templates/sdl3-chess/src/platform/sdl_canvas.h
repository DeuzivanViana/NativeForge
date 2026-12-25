#pragma once

#include <vector>

#include "platform/picture_cache.h"
#include "platform/shape_cache.h"
#include "platform/text_renderer.h"
#include "ui/canvas.h"

namespace nightfile::platform {

/// Draws the screens with SDL's 2D renderer.
class SdlCanvas final : public ui::Canvas {
public:
    SdlCanvas(SDL_Renderer* renderer, float unit)
        : renderer_(renderer), shapes_(renderer), pictures_(renderer), text_(renderer, unit) {}

    void beginFrame(ui::Rgba background);
    void endFrame();

    void fill(const ui::Rect& rect, ui::Rgba color, float cornerRadius) override;
    void disc(ui::Point center, float radius, ui::Rgba color) override;
    void ring(ui::Point center, float radius, float thickness, ui::Rgba color) override;
    void piece(chess::Piece piece, const ui::Rect& rect, float opacity) override;
    void icon(ui::Icon icon, const ui::Rect& rect, ui::Rgba color) override;
    void text(std::string_view text, const ui::Rect& rect, ui::TextStyle style, ui::Rgba color, ui::Align align) override;
    float textWidth(std::string_view text, ui::TextStyle style) override { return text_.width(text, style); }
    void pushClip(const ui::Rect& rect) override;
    void popClip() override;

private:
    void applyClip();

    SDL_Renderer* renderer_;
    ShapeCache shapes_;
    PictureCache pictures_;
    TextRenderer text_;
    std::vector<SDL_Rect> clips_;
};

}  // namespace nightfile::platform
