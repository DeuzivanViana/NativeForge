#include "engine/move_chooser.h"

namespace nightfile::engine {

chess::Move MoveChooser::choose(const std::vector<ScoredMove>& moves, Score judgementError) {
    if (judgementError == 0) return moves.front().move;
    std::normal_distribution<double> error(0.0, judgementError);
    const ScoredMove* chosen = nullptr;
    double chosenScore = 0;
    for (const ScoredMove& candidate : moves) {
        const double score = candidate.score + error(random_);
        if (chosen != nullptr && score <= chosenScore) continue;
        chosen = &candidate;
        chosenScore = score;
    }
    return chosen->move;
}

}  // namespace nightfile::engine
