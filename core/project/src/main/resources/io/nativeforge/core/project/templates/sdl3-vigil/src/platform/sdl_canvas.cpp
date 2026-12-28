#include "platform/sdl_canvas.h"

#include <algorithm>
#include <cmath>

namespace vigil::platform {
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

void SdlCanvas::picture(const ui::PictureView& picture, const ui::Rect& rect) {
    const bool gray = picture.channels == 1;
    Uploaded& slot = pictures_[gray ? 1 : 0];
    if (!slot.texture || !(slot.size == picture.size)) {
        slot.texture.reset(SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, picture.size.width, picture.size.height));
        slot.size = picture.size;
        slot.number = picture.number + 1;  // whatever is in it is not this one
        // Gray ones are shown pixel by pixel, as they are analysed.
        SDL_SetTextureScaleMode(slot.texture.get(), gray ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);
    }
    void* pixels = nullptr;
    int pitch = 0;
    if (slot.number != picture.number && SDL_LockTexture(slot.texture.get(), nullptr, &pixels, &pitch)) {
        const uint8_t* from = picture.pixels;
        for (int y = 0; y < picture.size.height; y++) {
            auto* row = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(pixels) + y * pitch);
            for (int x = 0; x < picture.size.width; x++, from += picture.channels) {
                const uint8_t red = from[0], green = gray ? red : from[1], blue = gray ? red : from[2];
                row[x] = static_cast<uint32_t>(red) << 16 | static_cast<uint32_t>(green) << 8 | blue;
            }
        }
        SDL_UnlockTexture(slot.texture.get());
        slot.number = picture.number;
    }
    const SDL_FRect target = onWholePixels(rect);
    SDL_RenderTexture(renderer_, slot.texture.get(), nullptr, &target);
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

}  // namespace vigil::platform
