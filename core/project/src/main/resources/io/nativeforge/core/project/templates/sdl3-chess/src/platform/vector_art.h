#pragma once

#include <string>

#include "chess/piece.h"
#include "ui/canvas.h"

/// The pictures of the program, drawn for it as SVG text: sharp at any size, and nothing to load from disk.
namespace nightfile::platform {

std::string svgOf(chess::Piece piece);

/// White on transparent, to be tinted when drawn.
std::string svgOf(ui::Icon icon);

}  // namespace nightfile::platform
