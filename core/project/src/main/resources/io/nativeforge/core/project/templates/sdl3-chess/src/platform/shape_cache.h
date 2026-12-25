#pragma once

#include <map>
#include <utility>

#include "platform/sdl_handles.h"

namespace nightfile::platform {

/// White discs and rings with smooth edges, which SDL's renderer cannot draw. They are made once per size
/// and tinted when drawn.
class ShapeCache {
public:
    explicit ShapeCache(SDL_Renderer* renderer) : renderer_(renderer) {}

    SDL_Texture* disc(int radius) { return ring(radius, radius); }
    /// A texture of 2 x [radius] pixels a side.
    SDL_Texture* ring(int radius, int thickness);

private:
    SDL_Renderer* renderer_;
    std::map<std::pair<int, int>, TextureHandle> textures_;
};

}  // namespace nightfile::platform
