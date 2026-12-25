#pragma once

#include <vector>

#include "chess/board.h"

namespace nightfile::chess {

/// Where the piece on [from] could go if nothing else stood in its way. A premove may use any of these
/// squares, because the opponent's answer can still open the line or bring a piece to capture.
std::vector<Square> reachableSquares(const Board& board, Square from);

}  // namespace nightfile::chess
