// Tells a thing from a change of light. Light and shadow leave the texture of what they fall on, a thing replaces it.
#pragma once

#include <cstdint>
#include <vector>

#include "background.h"
#include "grid.h"

namespace vigil::vision {

// A frame and what the detector found out about it so far.
struct Scene {
    GridSize size;
    const uint8_t* now;       // cells of this frame
    const uint8_t* before;    // and of the one before
    const uint8_t* marks;     // 1 where it differs from the empty scene
    const Background& empty;
};

struct Appearance {
    enum class Cause : uint8_t { Thing, Light, Shadow };

    Cause cause = Cause::Thing;
    float moving = 0;  // part of the cells that changed since the last frame
};

Appearance examine(const Scene& scene, const CellBox& box);

// How much of the empty scene's texture is still there, from 1 (all of it) to 0. When there is none to compare, 1.
float remainingTexture(const Scene& scene);

}  // namespace vigil::vision
