#pragma once

#include <cstddef>
#include <cstdint>

namespace claquete::media {

// How far a JPEG must be turned clockwise to be upright: phones store photos the way the sensor lies. 0 when the file
// does not say, or is something else.
int exifRotation(const uint8_t* file, size_t size);

}  // namespace claquete::media
