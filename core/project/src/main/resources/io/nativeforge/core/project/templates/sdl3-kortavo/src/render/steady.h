#pragma once

#include "timeline/motion_path.h"

namespace kortavo::render {

// How a picture is moved inside of its own edges, to stand still although the camera did not.
struct Hold {
    float x = 0, y = 0, turn = 0;  // what is in the middle, from the middle of the picture: in its heights, and radians
    float zoom = 1;                // so much larger that no edge gets into sight
};

// At a moment of the file. `amount`, over 0 to 1: a stronger one follows slower movements only and shows less of the
// picture. `aspect`: width by height of the picture.
Hold steadyAt(const timeline::MotionPath& path, Micros time, float amount, float aspect);

}  // namespace kortavo::render
