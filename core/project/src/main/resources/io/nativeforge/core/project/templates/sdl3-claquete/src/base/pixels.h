#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace claquete {

// A picture in memory: red, green, blue and alpha, a byte each, rows from the top. Alpha is not multiplied in.
struct Pixels {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;

    static Pixels blank(int width, int height) {
        return {width, height, std::vector<uint8_t>(static_cast<size_t>(width) * static_cast<size_t>(height) * 4)};
    }
    bool empty() const { return rgba.empty(); }
    uint8_t* at(int x, int y) { return rgba.data() + (static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) * 4; }
    const uint8_t* at(int x, int y) const { return const_cast<Pixels*>(this)->at(x, y); }
};

}  // namespace claquete
