#pragma once

#include <cstdint>

#include "chess/castling_rights.h"
#include "chess/piece.h"
#include "chess/square.h"

/// Random numbers that, combined with XOR, give a position a 64-bit key. Equal positions have equal keys, so
/// repetitions and already searched positions are found by comparing one number.
namespace nightfile::chess::zobrist {

using Key = std::uint64_t;

Key piece(Piece piece, Square square);
Key castling(CastlingRights rights);
Key enPassant(Square target);
Key blackToMove();

}  // namespace nightfile::chess::zobrist
