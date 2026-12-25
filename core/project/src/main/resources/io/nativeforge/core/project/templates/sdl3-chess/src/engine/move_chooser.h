#pragma once

#include <random>
#include <vector>

#include "engine/search.h"

namespace nightfile::engine {

/// Picks the move to play from the scored ones, with the errors of a weaker player.
class MoveChooser {
public:
    explicit MoveChooser(std::uint32_t seed) : random_(seed) {}

    /// [moves] is not empty and has the best one first.
    chess::Move choose(const std::vector<ScoredMove>& moves, Score judgementError);

private:
    std::mt19937 random_;
};

}  // namespace nightfile::engine
