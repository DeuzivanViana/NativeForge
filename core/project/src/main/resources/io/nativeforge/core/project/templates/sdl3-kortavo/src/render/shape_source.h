#pragma once

#include <vector>

#include "render/catalog.h"
#include "timeline/clip.h"

namespace kortavo::render {

// A shape in one moment: everything that is drawn, with nothing left that moves. Lengths are in canvas heights, places
// from the middle of the shape.
struct ShapeSource {
    struct AreaPoint {
        float x, y;
        bool begins;  // another loop: the one before goes back to where it began

        bool operator==(const AreaPoint&) const = default;
    };
    struct LinePoint {
        float x, y, along;  // along: the way from the beginning of the outline
        bool begins;        // no line comes here from the point before

        bool operator==(const LinePoint&) const = default;
    };
    struct Copy {
        float x, y, turn, scale, opacity;

        bool operator==(const Copy&) const = default;
    };

    std::vector<AreaPoint> area;        // what is filled: all that an odd number of loops lies around; empty: nothing
    std::vector<LinePoint> line;        // what is drawn along; empty: nothing
    std::vector<Copy> copies;           // at least one
    timeline::Fill fill = timeline::Fill::Plain;
    Color color, second, strokeColor;
    float gradient = 0, stroke = 0, dash = 0, glow = 0;
    float width = 0, height = 0;            // of one copy with its line and glow
    float allWidth = 0, allHeight = 0;      // of all copies

    bool isSingle() const { return copies.size() == 1 && copies.front() == Copy{0, 0, 0, 1, 1}; }
    bool operator==(const ShapeSource&) const = default;
};

// How far the strongest glow is seen.
constexpr float kGlowReach = 0.09f;

ShapeSource shapeAt(const timeline::ShapeContent& shape, Micros time);

// The ways of a path in one moment as rows of points, before its corners are rounded, in canvas heights. `from` says
// after which node each point comes.
struct Way {
    std::vector<timeline::Point> points;
    std::vector<size_t> from;
};
Way wayOf(const timeline::Contour& contour, Micros time, float width, float height);

// The outline of a ready shape in one moment, from -1 to 1.
std::vector<OutlinePoint> outlineAt(const timeline::ShapeContent& shape, Micros time);

}  // namespace kortavo::render
