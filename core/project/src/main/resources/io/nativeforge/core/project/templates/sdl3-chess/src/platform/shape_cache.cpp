#include "platform/shape_cache.h"

#include <algorithm>
#include <cmath>

namespace nightfile::platform {
namespace {

/// How much of a pixel at [distance] from the center is inside a circle of [radius].
float coverage(float distance, float radius) { return std::clamp(radius - distance + 0.5F, 0.0F, 1.0F); }

SurfaceHandle paintRing(int radius, int thickness) {
    const int side = 2 * radius;
    SurfaceHandle surface(SDL_CreateSurface(side, side, SDL_PIXELFORMAT_RGBA32));
    if (!surface) return nullptr;
    const auto outer = static_cast<float>(radius);
    const float inner = outer - static_cast<float>(thickness);
    for (int y = 0; y < side; ++y) {
        auto* pixel = static_cast<Uint8*>(surface->pixels) + y * surface->pitch;
        for (int x = 0; x < side; ++x) {
            const float distance = std::hypot(static_cast<float>(x) + 0.5F - outer, static_cast<float>(y) + 0.5F - outer);
            const float hole = inner > 0 ? coverage(distance, inner) : 0;
            const float alpha = std::max(coverage(distance, outer) - hole, 0.0F);
            pixel[0] = pixel[1] = pixel[2] = SDL_ALPHA_OPAQUE;
            pixel[3] = static_cast<Uint8>(std::lround(alpha * SDL_ALPHA_OPAQUE));
            pixel += 4;
        }
    }
    return surface;
}

}  // namespace

SDL_Texture* ShapeCache::ring(int radius, int thickness) {
    TextureHandle& texture = textures_[{radius, thickness}];
    if (!texture) {
        if (const SurfaceHandle surface = paintRing(radius, thickness)) {
            texture.reset(SDL_CreateTextureFromSurface(renderer_, surface.get()));
        }
    }
    return texture.get();
}

}  // namespace nightfile::platform
