#pragma once

#include <array>

#include "chess/board.h"

namespace nightfile::chess {

inline constexpr std::array<Offset, 4> kStraightSteps{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
inline constexpr std::array<Offset, 4> kDiagonalSteps{{{1, 1}, {1, -1}, {-1, 1}, {-1, -1}}};
inline constexpr std::array<Offset, 8> kKingSteps{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}}};
inline constexpr std::array<Offset, 8> kKnightSteps{{{1, 2}, {2, 1}, {2, -1}, {1, -2}, {-1, -2}, {-2, -1}, {-2, 1}, {-1, 2}}};

/// True when a piece of [attacker] could capture on [target], pins aside.
bool isAttacked(const Board& board, Square target, Color attacker);

}  // namespace nightfile::chess
