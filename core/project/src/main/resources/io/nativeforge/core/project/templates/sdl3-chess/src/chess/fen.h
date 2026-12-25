#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "chess/position.h"

namespace nightfile::chess {

/// Reads a position in Forsyth-Edwards Notation; nothing when the text is malformed.
std::optional<Position> parseFen(std::string_view text);

std::string toFen(const Position& position);

}  // namespace nightfile::chess
