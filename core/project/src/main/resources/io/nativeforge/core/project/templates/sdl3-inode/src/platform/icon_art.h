#pragma once

#include <string>

#include "ui/icon.h"

namespace inode::platform {

// The drawing of an icon as an SVG document, in white.
std::string svgOf(ui::Icon icon);

}  // namespace inode::platform
