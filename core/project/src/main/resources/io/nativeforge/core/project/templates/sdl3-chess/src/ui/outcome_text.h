#pragma once

#include <string>

#include "chess/outcome.h"

namespace nightfile::ui {

/// "You won", "You lost" or "Draw".
std::string titleOf(const chess::Outcome& outcome, chess::Color player);

/// "by checkmate" and so on.
std::string explanationOf(chess::EndReason reason);

}  // namespace nightfile::ui
