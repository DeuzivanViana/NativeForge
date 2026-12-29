#pragma once

#include "base/pixels.h"

namespace kortavo::render {

// What a colorist looks at besides the picture: on the left how light each of its columns is, from black at the bottom to
// white at the top, and on the right how much there is of each red, green and blue.
Pixels scopesOf(const Pixels& picture);

}  // namespace kortavo::render
