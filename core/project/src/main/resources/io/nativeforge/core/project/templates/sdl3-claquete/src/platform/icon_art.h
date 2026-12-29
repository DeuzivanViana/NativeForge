#pragma once

#include <string>

#include "ui/icon.h"

namespace claquete::platform {

// An icon as an SVG picture in white, to be tinted.
std::string svgOf(ui::Icon icon);

}  // namespace claquete::platform
