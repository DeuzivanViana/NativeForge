// The linear classifier of PersonClassifier: 36 weights for each of its 5 x 11 blocks, column by column.
#pragma once

#include <array>

namespace vigil::vision {

extern const std::array<float, 1980> kPersonWeights;
extern const float kPersonBias;

}  // namespace vigil::vision
