#pragma once

#include "chess/move.h"
#include "chess/position.h"

namespace nightfile::chess {

/// Every move that follows the rules, for the side to move.
MoveList legalMoves(const Position& position);

/// Moves by the movement of the pieces alone: some may leave the own king in check.
MoveList pseudoLegalMoves(const Position& position);

/// The pseudo-legal moves that capture or promote.
MoveList pseudoLegalCaptures(const Position& position);

/// True when [next], reached by a pseudo-legal move, does not leave the king of the side that moved in check.
bool isLegalAfterMove(const Position& next);

bool hasLegalMove(const Position& position);

}  // namespace nightfile::chess
