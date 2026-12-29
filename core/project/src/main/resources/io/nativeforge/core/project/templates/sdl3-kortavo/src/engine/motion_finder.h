#pragma once

#include <vector>

#include "base/progress.h"
#include "engine/devices.h"
#include "media/media_library.h"
#include "timeline/motion_path.h"

namespace kortavo::engine {

// A picture of light alone, 0 to 255.
struct GrayPicture {
    int width = 0, height = 0;
    std::vector<float> light;

    float at(int x, int y) const { return light[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)]; }
};
GrayPicture grayOf(const Pixels& pixels);

// How far the whole picture moved from one frame to the next. What moves in front of it, such as a person, counts little.
// No movement when the two have nothing in common, as at a cut.
timeline::Shift movementBetween(const GrayPicture& before, const GrayPicture& after);

// Follows the picture of a video from `from` to `to`, on the thread that calls it.
Status findMotion(const timeline::Asset& asset, Micros from, Micros to, media::MediaLibrary& library, Graphics& graphics, Progress& progress, timeline::MotionPath& path);

}  // namespace kortavo::engine
