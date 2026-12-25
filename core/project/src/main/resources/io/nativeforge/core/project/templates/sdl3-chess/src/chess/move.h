#pragma once

#include <vector>

#include "chess/piece.h"
#include "chess/square.h"

namespace nightfile::chess {

/// A move as a player makes it. Castling is the king's two-square step.
struct Move {
    Square from;
    Square to;
    PieceKind promotion = PieceKind::None;

    constexpr bool isPromotion() const { return promotion != PieceKind::None; }
    constexpr bool operator==(const Move&) const = default;
};

using MoveList = std::vector<Move>;

}  // namespace nightfile::chess
