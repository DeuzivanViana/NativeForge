#pragma once

#include <vector>

#include "chess/game_record.h"

namespace nightfile::game {

/// Pieces [color] has captured in the first [ply] moves, the least valuable first.
std::vector<chess::PieceKind> capturedPieces(const chess::GameRecord& game, int ply, chess::Color color);

/// How many points of material [color] is ahead (pawn 1, knight and bishop 3, rook 5, queen 9); negative if behind.
int materialLead(const chess::Board& board, chess::Color color);

}  // namespace nightfile::game
