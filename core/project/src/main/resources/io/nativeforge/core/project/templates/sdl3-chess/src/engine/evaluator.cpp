#include "engine/evaluator.h"

#include "chess/outcome.h"
#include "engine/evaluation_terms.h"

namespace nightfile::engine {
namespace {

/// Few enough pieces left for a draw by insufficient material to be possible.
constexpr int kAlmostNoPiecesPhase = 2;

Score blend(PhasedScore score, int phase) {
    constexpr int kFull = PositionSummary::kFullPhase;
    return (score.middlegame * phase + score.endgame * (kFull - phase)) / kFull;
}

}  // namespace

Score Evaluator::evaluate(const chess::Position& position) const {
    const PositionSummary summary(position.board());
    if (summary.phase() <= kAlmostNoPiecesPhase && chess::isMaterialInsufficient(position.board())) return kDraw;

    const chess::Color us = position.sideToMove();
    PhasedScore total;
    for (const auto& term : terms_) {
        total += term->scoreFor(us, summary) - term->scoreFor(chess::opposite(us), summary);
    }
    return blend(total, summary.phase());
}

Evaluator makeStandardEvaluator() {
    Evaluator::Terms terms;
    terms.push_back(std::make_unique<PiecesTerm>());
    terms.push_back(std::make_unique<BishopPairTerm>());
    terms.push_back(std::make_unique<PawnStructureTerm>());
    terms.push_back(std::make_unique<RookFileTerm>());
    terms.push_back(std::make_unique<KingShelterTerm>());
    return Evaluator(std::move(terms));
}

}  // namespace nightfile::engine
