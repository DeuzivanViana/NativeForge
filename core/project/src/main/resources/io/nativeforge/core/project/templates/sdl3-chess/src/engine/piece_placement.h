#pragma once

#include "engine/evaluation_term.h"

namespace nightfile::engine {

/// How good [square] is for [piece], on top of the value of the piece.
PhasedScore placementScore(chess::Piece piece, chess::Square square);

}  // namespace nightfile::engine
