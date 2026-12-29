// Turns rows of points into few nodes with curves between them.
#pragma once

#include <vector>

#include "timeline/clip.h"

namespace kortavo::edit {

// A row of points and which of them are corners. All others lie on curves.
struct Run {
    std::vector<timeline::Point> points;
    std::vector<char> corners;
    bool closed = true;
};

// The curves stay within `tolerance` of the points.
timeline::Contour fitted(const Run& run, float tolerance);

// Marks where the way turns sharply, looking `reach` ahead and back along it.
void findCorners(Run& run, float reach, float degrees);

}  // namespace kortavo::edit
