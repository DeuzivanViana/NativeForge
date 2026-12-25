#pragma once

#include <optional>

#include "chess/piece.h"

namespace nightfile::chess {

/// The English letter of a piece, in upper case: P N B R Q K.
char letterOf(PieceKind kind);

/// The piece of an upper-case letter.
std::optional<PieceKind> pieceKindOf(char letter);

}  // namespace nightfile::chess
