#pragma once

#include <vector>

#include "timeline/clip.h"

namespace freecut::render {

// A shape in one moment: everything that is drawn, with nothing left that moves. Lengths are in canvas heights, places
// from the middle of the shape.
struct ShapeSource {
    struct LinePoint {
        float x, y, along;  // along: the way from the beginning of the outline
        bool begins;        // no line comes here from the point before

        bool operator==(const LinePoint&) const = default;
    };
    struct Copy {
        float x, y, turn, scale, opacity;

        bool operator==(const Copy&) const = default;
    };

    std::vector<timeline::Point> area;  // what is filled; empty: nothing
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

// No outline has more points: the shader holds this many.
constexpr size_t kMostPoints = 80, kMostLinePoints = kMostPoints + 4;

// How far the strongest glow is seen.
constexpr float kGlowReach = 0.09f;

ShapeSource shapeAt(const timeline::ShapeContent& shape, Micros time);

}  // namespace freecut::render
