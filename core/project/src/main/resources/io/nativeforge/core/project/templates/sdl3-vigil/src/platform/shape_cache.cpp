#include "platform/shape_cache.h"

#include <algorithm>
#include <cmath>

namespace vigil::platform {
namespace {

// How much of a pixel at `distance` from the centre is inside a circle of `radius`.
float coverage(float distance, float radius) { return std::clamp(radius - distance + 0.5f, 0.0f, 1.0f); }

SurfaceHandle paint(int radius, int thickness) {
    const int side = 2 * radius + 1;
    SurfaceHandle surface(SDL_CreateSurface(side, side, SDL_PIXELFORMAT_RGBA32));
    if (!surface) return nullptr;
    const auto outer = static_cast<float>(radius);
    const float inner = outer - static_cast<float>(thickness);
    // From the centre of a pixel to the centre of the corner's circle; the middle row and column are straight.
    const auto offset = [radius](int position) { return static_cast<float>(std::abs(position - radius)) - (position == radius ? 0.0f : 0.5f); };
    for (int y = 0; y < side; y++) {
        auto* pixel = static_cast<Uint8*>(surface->pixels) + y * surface->pitch;
        for (int x = 0; x < side; x++) {
            const float distance = std::hypot(offset(x), offset(y));
            const float hole = inner > 0 ? coverage(distance, inner) : 0;
            const float alpha = std::max(coverage(distance, outer) - hole, 0.0f);
            pixel[0] = pixel[1] = pixel[2] = SDL_ALPHA_OPAQUE;
            pixel[3] = static_cast<Uint8>(std::lround(alpha * SDL_ALPHA_OPAQUE));
            pixel += 4;
        }
    }
    return surface;
}

}  // namespace

SDL_Texture* ShapeCache::corners(int radius, int thickness) {
    TextureHandle& texture = textures_[{radius, thickness}];
    if (!texture) {
        if (const SurfaceHandle surface = paint(radius, thickness)) texture.reset(SDL_CreateTextureFromSurface(renderer_, surface.get()));
    }
    return texture.get();
}

}  // namespace vigil::platform
