#pragma once

#include "engine/evaluation_term.h"

namespace nightfile::engine {

/// What a piece is worth on average, in hundredths of a pawn.
constexpr Score pieceValue(chess::PieceKind kind) {
    constexpr Score kValues[chess::kPieceKindCount] = {0, 100, 320, 335, 500, 950, 0};
    return kValues[chess::indexOf(kind)];
}

/// The value of the pieces and how well placed each one is.
class PiecesTerm final : public EvaluationTerm {
public:
    PhasedScore scoreFor(chess::Color color, const PositionSummary& summary) const override;
};

/// Two bishops cover both colors of squares.
class BishopPairTerm final : public EvaluationTerm {
public:
    PhasedScore scoreFor(chess::Color color, const PositionSummary& summary) const override;
};

/// Doubled and isolated pawns are weak; passed pawns are strong.
class PawnStructureTerm final : public EvaluationTerm {
public:
    PhasedScore scoreFor(chess::Color color, const PositionSummary& summary) const override;
};

/// Rooks like files without pawns.
class RookFileTerm final : public EvaluationTerm {
public:
    PhasedScore scoreFor(chess::Color color, const PositionSummary& summary) const override;
};

/// A king is safer behind its own pawns while there are pieces to attack it.
class KingShelterTerm final : public EvaluationTerm {
public:
    PhasedScore scoreFor(chess::Color color, const PositionSummary& summary) const override;
};

}  // namespace nightfile::engine
