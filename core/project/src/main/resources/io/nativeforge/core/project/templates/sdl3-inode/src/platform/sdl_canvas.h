#pragma once

#include "platform/icon_cache.h"
#include "platform/shape_cache.h"
#include "platform/text_renderer.h"
#include "ui/canvas.h"

namespace inode::platform {

// Draws the screens with SDL's 2D renderer.
class SdlCanvas final : public ui::Canvas {
public:
    SdlCanvas(SDL_Renderer* renderer, float unit) : renderer_(renderer), shapes_(renderer), icons_(renderer), text_(renderer, unit) {}

    void beginFrame(ui::Color background);
    void endFrame();

    void fill(const ui::Rect& rect, ui::Color color, float radius) override;
    void outline(const ui::Rect& rect, ui::Color color, float radius, float thickness) override;
    void icon(ui::Icon icon, const ui::Rect& rect, ui::Color color) override;
    void text(ui::Font font, std::string_view text, ui::Point topLeft, ui::Color color) override { text_.draw(font, text, topLeft, color); }
    float textWidth(ui::Font font, std::string_view text) override { return text_.width(font, text); }
    float textHeight(ui::Font font) const override { return text_.height(font); }
    size_t fitLength(ui::Font font, std::string_view text, float width) override { return text_.fitLength(font, text, width); }
    void setClip(const std::optional<ui::Rect>& clip) override;

private:
    void drawCorners(const SDL_FRect& target, ui::Color color, int radius, int thickness);

    SDL_Renderer* renderer_;
    ShapeCache shapes_;
    IconCache icons_;
    TextRenderer text_;
};

}  // namespace inode::platform
