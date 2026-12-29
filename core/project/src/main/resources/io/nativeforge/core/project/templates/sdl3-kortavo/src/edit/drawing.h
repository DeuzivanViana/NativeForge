#pragma once

#include <vector>

#include "edit/placement.h"

namespace kortavo::edit {

struct Pen {
    Color color;
    float width = 0.014f;  // in canvas heights
    bool drawsItself = false;
};

// A line drawn by a finger becomes a shape at its place. `points` are in canvas heights from the middle of the canvas.
// None when it is too short to be one.
ClipId addDrawing(Project& project, const std::vector<timeline::Point>& points, const Pen& pen, Micros at, Micros duration);

// The points that matter: what is left out lies closer than `tolerance` to the line between the others.
std::vector<timeline::Point> simplified(const std::vector<timeline::Point>& points, float tolerance);

}  // namespace kortavo::edit
