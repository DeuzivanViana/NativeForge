#pragma once

#include <string>

#include "ui/icon.h"

namespace freecut::platform {

// An icon as an SVG picture in white, to be tinted.
std::string svgOf(ui::Icon icon);

}  // namespace freecut::platform
