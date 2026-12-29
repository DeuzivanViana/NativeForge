#pragma once

#include <array>
#include <vector>

#include "render/shape_source.h"

namespace kortavo::gl {

// The lines of a shape, sorted into bands from its top to its bottom. A letter has a hundred of them and a pixel needs
// only a few: those beside it, for the distance, and those at its height, to know whether it is inside.
struct ShapeBands {
    struct Edge {
        float ax, ay, bx, by, from, to;  // from, to: how far along the outline its ends are
    };
    struct Band {
        int areaFrom, areaCount, lineFrom, lineCount;  // texels and lines
    };

    // `density`: pixels in a canvas height.
    ShapeBands(const render::ShapeSource& source, float density);

    std::vector<Edge> edges, line;
    std::vector<Band> all;
    std::vector<float> numbers;  // of all bands, one after the other
};

}  // namespace kortavo::gl
