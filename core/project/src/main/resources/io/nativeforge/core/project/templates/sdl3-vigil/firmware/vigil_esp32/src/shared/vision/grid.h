// The frame made small: each cell is the average of a square of pixels. It takes the noise of the sensor away and is all
// the detector remembers of a frame, which is what makes it fit in an ESP32.
#pragma once

#include <cstdint>
#include <vector>

#include "image.h"

namespace vigil::vision {

struct GridSize {
    int width = 0, height = 0;
    int cell = 1;  // side of a cell, in pixels

    int cells() const { return width * height; }
    bool operator==(const GridSize& other) const { return width == other.width && height == other.height && cell == other.cell; }

    // The finest grid whose long side has at most `longSide` cells.
    static GridSize of(const GrayImage& image, int longSide);
};

// Writes the average of each cell to `cells`, which has room for size.cells().
void reduce(const GrayImage& image, const GridSize& size, uint8_t* cells);

// A rectangle of cells; right and bottom are outside of it.
struct CellBox {
    int left = 0, top = 0, right = 0, bottom = 0;

    int width() const { return right - left; }
    int height() const { return bottom - top; }
    float centerX() const { return static_cast<float>(left + right) / 2; }
    float centerY() const { return static_cast<float>(top + bottom) / 2; }
    void include(const CellBox& other);
};

}  // namespace vigil::vision
