// A picture in shades of gray that belongs to someone else: one byte per pixel, rows without padding.
#pragma once

#include <cstdint>

namespace vigil::vision {

struct GrayImage {
    const uint8_t* pixels = nullptr;
    int width = 0;
    int height = 0;

    const uint8_t* row(int y) const { return pixels + static_cast<long>(y) * width; }
};

}  // namespace vigil::vision
