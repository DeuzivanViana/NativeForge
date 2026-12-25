#include "chess/reach.h"

#include <span>

#include "chess/attacks.h"
#include "chess/castling_rights.h"

namespace nightfile::chess {
namespace {

using Squares = std::vector<Square>;

void addSteps(Squares& squares, Square from, std::span<const Offset> steps) {
    for (const Offset step : steps) {
        if (const auto to = from.shifted(step)) squares.push_back(*to);
    }
}

void addSlides(Squares& squares, Square from, std::span<const Offset> steps) {
    for (const Offset step : steps) {
        for (auto to = from.shifted(step); to; to = to->shifted(step)) squares.push_back(*to);
    }
}

void addPawnReach(Squares& squares, Square from, Color color) {
    const int forward = forwardStep(color);
    addSteps(squares, from, std::array<Offset, 3>{{{0, forward}, {-1, forward}, {1, forward}}});
    if (from.rank() == pawnStartRank(color)) squares.emplace_back(from.file(), from.rank() + 2 * forward);
}

void addKingReach(Squares& squares, Square from, Color color) {
    addSteps(squares, from, kKingSteps);
    if (from != Square(kKingStartFile, homeRank(color))) return;
    for (const CastlingLane& lane : kCastlingLanes) squares.emplace_back(lane.kingTo, from.rank());
}

}  // namespace

std::vector<Square> reachableSquares(const Board& board, Square from) {
    const Piece piece = board.at(from);
    Squares squares;
    switch (piece.kind) {
        case PieceKind::Pawn: addPawnReach(squares, from, piece.color); break;
        case PieceKind::Knight: addSteps(squares, from, kKnightSteps); break;
        case PieceKind::Bishop: addSlides(squares, from, kDiagonalSteps); break;
        case PieceKind::Rook: addSlides(squares, from, kStraightSteps); break;
        case PieceKind::Queen: addSlides(squares, from, kKingSteps); break;
        case PieceKind::King: addKingReach(squares, from, piece.color); break;
        case PieceKind::None: break;
    }
    return squares;
}

}  // namespace nightfile::chess
