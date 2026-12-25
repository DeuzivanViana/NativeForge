#pragma once

#include <chrono>
#include <optional>

#include "chess/game_record.h"

namespace nightfile::game {

/// How much time the side to move has, when the game is played with clocks.
struct TimeBudget {
    std::chrono::milliseconds remaining;
    std::chrono::milliseconds increment;
};

/// Finds moves in the background. The CPU opponent and the hints are both advisors; the session does not
/// know how they think, so a stronger engine or an online player can take their place.
class MoveAdvisor {
public:
    virtual ~MoveAdvisor() = default;

    /// Starts looking for a move in the current position of [game], dropping any earlier request.
    virtual void start(const chess::GameRecord& game, int level, std::optional<TimeBudget> budget) = 0;
    /// The move, once, as soon as it is ready.
    virtual std::optional<chess::Move> takeMove() = 0;
    virtual void cancel() = 0;
};

}  // namespace nightfile::game
