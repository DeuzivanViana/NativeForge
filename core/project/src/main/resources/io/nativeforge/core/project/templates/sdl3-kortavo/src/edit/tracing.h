#pragma once

#include "base/pixels.h"
#include "timeline/clip.h"

namespace kortavo::edit {

// The edges of what is light in a picture, as curves in pixels: outer edges and those of the holes, for shapes that are
// filled where an odd number of them lies around. Never more than kMostNodes nodes.
timeline::Path traced(const Pixels& picture);

}  // namespace kortavo::edit
