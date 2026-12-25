#pragma once

#include "engine/position_summary.h"
#include "engine/score.h"

namespace nightfile::engine {

/// A score for the middlegame and one for the endgame; the evaluator blends them as pieces leave the board.
struct PhasedScore {
    Score middlegame = 0;
    Score endgame = 0;

    constexpr PhasedScore& operator+=(PhasedScore other) {
        middlegame += other.middlegame;
        endgame += other.endgame;
        return *this;
    }
    constexpr PhasedScore operator-(PhasedScore other) const {
        return {middlegame - other.middlegame, endgame - other.endgame};
    }
    constexpr PhasedScore operator*(int factor) const { return {middlegame * factor, endgame * factor}; }
};

/// One idea about what makes a position good. New ideas are new classes; the evaluator does not change.
class EvaluationTerm {
public:
    virtual ~EvaluationTerm() = default;

    /// How much this idea favours [color].
    virtual PhasedScore scoreFor(chess::Color color, const PositionSummary& summary) const = 0;
};

}  // namespace nightfile::engine
