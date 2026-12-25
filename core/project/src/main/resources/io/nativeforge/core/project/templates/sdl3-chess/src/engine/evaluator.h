#pragma once

#include <memory>
#include <vector>

#include "chess/position.h"
#include "engine/evaluation_term.h"

namespace nightfile::engine {

/// Judges a position without looking ahead, by adding up its terms.
class Evaluator {
public:
    using Terms = std::vector<std::unique_ptr<const EvaluationTerm>>;

    explicit Evaluator(Terms terms) : terms_(std::move(terms)) {}

    /// The score for the side to move.
    Score evaluate(const chess::Position& position) const;

private:
    Terms terms_;
};

/// The evaluator with every term the engine knows.
Evaluator makeStandardEvaluator();

}  // namespace nightfile::engine
