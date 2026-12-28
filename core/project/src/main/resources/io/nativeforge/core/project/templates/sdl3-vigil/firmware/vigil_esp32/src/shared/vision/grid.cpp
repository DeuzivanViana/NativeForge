#include "grid.h"

#include <algorithm>

namespace vigil::vision {

GridSize GridSize::of(const GrayImage& image, int longSide) {
    GridSize size;
    size.cell = std::max(1, (std::max(image.width, image.height) + longSide - 1) / longSide);
    size.width = image.width / size.cell;
    size.height = image.height / size.cell;
    return size;
}

void reduce(const GrayImage& image, const GridSize& size, uint8_t* cells) {
    const int pixels = size.cell * size.cell;
    for (int y = 0; y < size.height; y++) {
        for (int x = 0; x < size.width; x++) {
            int sum = pixels / 2;
            for (int row = 0; row < size.cell; row++) {
                const uint8_t* pixel = image.row(y * size.cell + row) + x * size.cell;
                for (int i = 0; i < size.cell; i++) sum += pixel[i];
            }
            *cells++ = static_cast<uint8_t>(sum / pixels);
        }
    }
}

void CellBox::include(const CellBox& other) {
    left = std::min(left, other.left);
    top = std::min(top, other.top);
    right = std::max(right, other.right);
    bottom = std::max(bottom, other.bottom);
}

}  // namespace vigil::vision
