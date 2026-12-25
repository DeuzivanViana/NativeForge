#include "chess/attacks.h"

#include <span>

namespace nightfile::chess {
namespace {

bool hasPieceOneStepAway(const Board& board, Square target, std::span<const Offset> steps, Piece wanted) {
    for (const Offset step : steps) {
        const auto square = target.shifted(step);
        if (square && board.at(*square) == wanted) return true;
    }
    return false;
}

Piece firstPieceAlong(const Board& board, Square start, Offset step) {
    for (auto square = start.shifted(step); square; square = square->shifted(step)) {
        if (!board.isEmpty(*square)) return board.at(*square);
    }
    return {};
}

bool hasSliderAlong(const Board& board, Square target, std::span<const Offset> steps, PieceKind slider, Color attacker) {
    for (const Offset step : steps) {
        const Piece piece = firstPieceAlong(board, target, step);
        if (piece.is(slider, attacker) || piece.is(PieceKind::Queen, attacker)) return true;
    }
    return false;
}

bool isAttackedByPawn(const Board& board, Square target, Color attacker) {
    const int towardsPawn = -forwardStep(attacker);
    const std::array<Offset, 2> steps{{{-1, towardsPawn}, {1, towardsPawn}}};
    return hasPieceOneStepAway(board, target, steps, {PieceKind::Pawn, attacker});
}

}  // namespace

bool isAttacked(const Board& board, Square target, Color attacker) {
    return isAttackedByPawn(board, target, attacker) ||
           hasPieceOneStepAway(board, target, kKnightSteps, {PieceKind::Knight, attacker}) ||
           hasSliderAlong(board, target, kDiagonalSteps, PieceKind::Bishop, attacker) ||
           hasSliderAlong(board, target, kStraightSteps, PieceKind::Rook, attacker) ||
           hasPieceOneStepAway(board, target, kKingSteps, {PieceKind::King, attacker});
}

}  // namespace nightfile::chess
