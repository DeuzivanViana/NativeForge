#pragma once

#include <map>
#include <utility>

#include "platform/sdl_handles.h"

namespace vigil::platform {

// White rounded corners with smooth edges, which SDL's renderer cannot draw. Each size is made once and tinted
// when drawn.
class ShapeCache {
public:
    explicit ShapeCache(SDL_Renderer* renderer) : renderer_(renderer) {}

    // The four corners of a rounded rectangle and one row and column between them, to stretch as a 9-grid: a square
    // of 2 x `radius` + 1 pixels. With a `thickness` below the radius only the border is painted.
    SDL_Texture* corners(int radius, int thickness);

private:
    SDL_Renderer* renderer_;
    std::map<std::pair<int, int>, TextureHandle> textures_;
};

}  // namespace vigil::platform
