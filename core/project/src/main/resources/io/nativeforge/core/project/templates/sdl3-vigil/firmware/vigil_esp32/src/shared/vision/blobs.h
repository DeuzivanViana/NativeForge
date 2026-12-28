// Groups of neighbouring cells that differ from the empty scene.
#pragma once

#include <cstdint>
#include <vector>

#include "grid.h"

namespace vigil::vision {

struct Blob {
    CellBox box;
    int cells = 0;
};

class BlobFinder {
public:
    void resize(const GridSize& size);

    // Removes lone cells from `marks` (1: differs, 0: does not), fills small holes and groups the rest. Pieces that are
    // almost touching count as one: a person in clothes of the wall's color comes apart. Blobs of fewer than `least` cells are
    // left out. The result is valid until the next call, with the largest first.
    const std::vector<Blob>& find(std::vector<uint8_t>& marks, int least);

private:
    void clean(std::vector<uint8_t>& marks);
    Blob flood(int start, std::vector<uint8_t>& pending);
    void joinNeighbours();

    static constexpr size_t kMostBlobs = 24;

    GridSize size_;
    std::vector<uint8_t> scratch_;
    std::vector<uint16_t> stack_;
    std::vector<Blob> blobs_;
};

}  // namespace vigil::vision
