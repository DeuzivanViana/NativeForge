#include "platform/sdl_canvas.h"

#include <algorithm>
#include <cmath>

namespace nightfile::platform {
namespace {

/// Edges on whole pixels: parts of a shape then meet without gaps.
SDL_FRect onWholePixels(const ui::Rect& rect) {
    const float x = std::round(rect.x);
    const float y = std::round(rect.y);
    return {x, y, std::round(rect.right()) - x, std::round(rect.bottom()) - y};
}

/// A square texture drawn on whole pixels stays as sharp as it was made.
SDL_FRect onWholePixels(const ui::Rect& rect, int size) {
    return {std::round(rect.x), std::round(rect.y), static_cast<float>(size), static_cast<float>(size)};
}

void tint(SDL_Texture* texture, ui::Rgba color) {
    SDL_SetTextureColorMod(texture, color.red, color.green, color.blue);
    SDL_SetTextureAlphaMod(texture, color.alpha);
}

int toPixels(float length) { return static_cast<int>(std::lround(length)); }

}  // namespace

void SdlCanvas::beginFrame(ui::Rgba background) {
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer_, background.red, background.green, background.blue, background.alpha);
    SDL_RenderClear(renderer_);
}

void SdlCanvas::endFrame() {
    text_.endFrame();
    SDL_RenderPresent(renderer_);
}

void SdlCanvas::fill(const ui::Rect& rect, ui::Rgba color, float cornerRadius) {
    if (color.alpha == 0) return;
    const SDL_FRect target = onWholePixels(rect);
    const int radius = toPixels(std::floor(std::min({cornerRadius, target.w / 2, target.h / 2})));
    if (radius < 1) {
        SDL_SetRenderDrawColor(renderer_, color.red, color.green, color.blue, color.alpha);
        SDL_RenderFillRect(renderer_, &target);
        return;
    }
    SDL_Texture* corners = shapes_.disc(radius);
    if (corners == nullptr) return;
    tint(corners, color);
    const auto corner = static_cast<float>(radius);
    SDL_RenderTexture9Grid(renderer_, corners, nullptr, corner, corner, corner, corner, 1, &target);
}

void SdlCanvas::disc(ui::Point center, float radius, ui::Rgba color) { ring(center, radius, radius, color); }

void SdlCanvas::ring(ui::Point center, float radius, float thickness, ui::Rgba color) {
    const int pixels = std::max(toPixels(radius), 1);
    SDL_Texture* texture = shapes_.ring(pixels, std::max(toPixels(thickness), 1));
    if (texture == nullptr) return;
    tint(texture, color);
    const SDL_FRect target = onWholePixels(ui::Rect::squareAround(center, 2 * static_cast<float>(pixels)), 2 * pixels);
    SDL_RenderTexture(renderer_, texture, nullptr, &target);
}

void SdlCanvas::piece(chess::Piece piece, const ui::Rect& rect, float opacity) {
    const int size = toPixels(rect.width);
    SDL_Texture* texture = pictures_.piece(piece, size);
    if (texture == nullptr) return;
    SDL_SetTextureAlphaModFloat(texture, opacity);
    const SDL_FRect target = onWholePixels(rect, size);
    SDL_RenderTexture(renderer_, texture, nullptr, &target);
}

void SdlCanvas::icon(ui::Icon icon, const ui::Rect& rect, ui::Rgba color) {
    const int size = toPixels(rect.width);
    SDL_Texture* texture = pictures_.icon(icon, size);
    if (texture == nullptr) return;
    tint(texture, color);
    const SDL_FRect target = onWholePixels(rect, size);
    SDL_RenderTexture(renderer_, texture, nullptr, &target);
}

void SdlCanvas::text(std::string_view text, const ui::Rect& rect, ui::TextStyle style, ui::Rgba color, ui::Align align) {
    text_.draw(text, rect, style, color, align);
}

void SdlCanvas::pushClip(const ui::Rect& rect) {
    clips_.push_back({toPixels(rect.x), toPixels(rect.y), toPixels(rect.width), toPixels(rect.height)});
    applyClip();
}

void SdlCanvas::popClip() {
    clips_.pop_back();
    applyClip();
}

void SdlCanvas::applyClip() { SDL_SetRenderClipRect(renderer_, clips_.empty() ? nullptr : &clips_.back()); }

}  // namespace nightfile::platform
