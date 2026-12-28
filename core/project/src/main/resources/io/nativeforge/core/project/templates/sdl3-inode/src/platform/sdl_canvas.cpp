#include "platform/sdl_canvas.h"

#include <algorithm>
#include <cmath>

namespace inode::platform {
namespace {

// Edges on whole pixels: parts of a shape then meet without gaps.
SDL_FRect onWholePixels(const ui::Rect& rect) {
    const float x = std::round(rect.x), y = std::round(rect.y);
    return {x, y, std::round(rect.right()) - x, std::round(rect.bottom()) - y};
}

int radiusFor(const SDL_FRect& rect, float wanted) { return static_cast<int>(std::floor(std::min({wanted, (rect.w - 1) / 2, (rect.h - 1) / 2}))); }

void tint(SDL_Texture* texture, ui::Color color) {
    SDL_SetTextureColorMod(texture, color.r, color.g, color.b);
    SDL_SetTextureAlphaMod(texture, color.a);
}

int toPixels(float length) { return static_cast<int>(std::lround(length)); }

}  // namespace

void SdlCanvas::beginFrame(ui::Color background) {
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer_, background.r, background.g, background.b, background.a);
    SDL_RenderClear(renderer_);
}

void SdlCanvas::endFrame() {
    text_.endFrame();
    SDL_RenderPresent(renderer_);
}

void SdlCanvas::fill(const ui::Rect& rect, ui::Color color, float radius) {
    const SDL_FRect target = onWholePixels(rect);
    if (color.a == 0 || target.w <= 0 || target.h <= 0) return;
    if (const int pixels = radiusFor(target, radius); pixels >= 1) {
        drawCorners(target, color, pixels, pixels);
        return;
    }
    SDL_SetRenderDrawColor(renderer_, color.r, color.g, color.b, color.a);
    SDL_RenderFillRect(renderer_, &target);
}

void SdlCanvas::outline(const ui::Rect& rect, ui::Color color, float radius, float thickness) {
    const SDL_FRect target = onWholePixels(rect);
    if (target.w <= 0 || target.h <= 0) return;
    drawCorners(target, color, std::max(radiusFor(target, radius), 1), std::max(toPixels(thickness), 1));
}

void SdlCanvas::drawCorners(const SDL_FRect& target, ui::Color color, int radius, int thickness) {
    SDL_Texture* corners = shapes_.corners(radius, thickness);
    if (corners == nullptr) return;
    tint(corners, color);
    const auto side = static_cast<float>(radius);
    SDL_RenderTexture9Grid(renderer_, corners, nullptr, side, side, side, side, 1, &target);
}

void SdlCanvas::icon(ui::Icon icon, const ui::Rect& rect, ui::Color color) {
    const int size = std::max(toPixels(rect.w), 1);
    SDL_Texture* texture = icons_.icon(icon, size);
    if (texture == nullptr) return;
    tint(texture, color);
    const SDL_FRect target{std::round(rect.x), std::round(rect.y), static_cast<float>(size), static_cast<float>(size)};
    SDL_RenderTexture(renderer_, texture, nullptr, &target);
}

void SdlCanvas::setClip(const std::optional<ui::Rect>& clip) {
    if (!clip) {
        SDL_SetRenderClipRect(renderer_, nullptr);
        return;
    }
    const SDL_FRect area = onWholePixels(*clip);
    const SDL_Rect pixels{toPixels(area.x), toPixels(area.y), toPixels(std::max(area.w, 0.0f)), toPixels(std::max(area.h, 0.0f))};
    SDL_SetRenderClipRect(renderer_, &pixels);
}

}  // namespace inode::platform
