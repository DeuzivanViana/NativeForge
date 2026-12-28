// Says how much a part of a picture looks like a whole upright person.
//
// It compares the directions of the edges (histogram of oriented gradients) with those of thousands of photos of
// pedestrians, by a linear classifier that others trained; person_weights.h has the numbers and where they come from. The
// picture is read in strips, so it needs 5 KB of memory instead of the 30 KB of the usual way.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "image.h"

namespace vigil::vision {

// A rectangle of the picture in pixels, twice as tall as wide. It may leave the picture.
struct PersonWindow {
    float x = 0, y = 0, height = 0;

    // The window that has a person in the middle of it, with the margin the classifier was trained with.
    static PersonWindow around(float centerX, float centerY, float personHeight);
};

class PersonClassifier {
public:
    // Above 0 it is more like a person than not; above 1 there is little doubt.
    float score(const GrayImage& image, const PersonWindow& window);

private:
    static constexpr int kWidth = 48, kHeight = 96;  // what the window is scaled to
    static constexpr int kCell = 8, kBlock = 2 * kCell, kBins = 9;
    static constexpr int kBlocksAcross = kWidth / kCell - 1, kBlocksDown = kHeight / kCell - 1;
    static constexpr int kBlockValues = 4 * kBins;

    using Histogram = std::array<float, kBlockValues>;

    void sampleRow(const GrayImage& image, const PersonWindow& window, int y, float* out) const;
    void loadGradients(const GrayImage& image, const PersonWindow& window, int firstRow, int lastRow);
    Histogram describe(int blockX) const;

    // Gradients of the 16 rows of the current row of blocks: strength, and direction in 256ths of half a turn.
    std::array<std::array<float, kWidth>, kBlock> strength_{};
    std::array<std::array<uint8_t, kWidth>, kBlock> direction_{};
    size_t stripStart_ = 0;  // which of them is the first
};

}  // namespace vigil::vision
