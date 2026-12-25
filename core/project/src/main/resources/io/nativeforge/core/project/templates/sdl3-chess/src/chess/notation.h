#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "chess/position.h"

namespace nightfile::chess {

/// Standard algebraic notation of a legal [move] played in [position]: "Nbd7", "exd8=Q+", "O-O".
std::string toSan(const Position& position, Move move);

/// Coordinates, as in "e2e4" or "a7a8q".
std::string toCoordinates(Move move);
std::optional<Move> parseCoordinates(std::string_view text);

}  // namespace nightfile::chess
