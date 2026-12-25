#include "engine/evaluation_terms.h"

#include <algorithm>
#include <bit>
#include <cstdlib>

#include "engine/piece_placement.h"

namespace nightfile::engine {
namespace {

using chess::Color;
using chess::PieceKind;
using chess::Square;

constexpr PhasedScore kBishopPair{25, 45};
constexpr PhasedScore kDoubledPawn{-10, -20};
constexpr PhasedScore kIsolatedPawn{-12, -15};
constexpr PhasedScore kOpenFile{25, 15};
constexpr PhasedScore kHalfOpenFile{12, 8};
constexpr PhasedScore kMissingShelterPawn{-18, 0};

/// By the steps the pawn has made: the closer to promotion, the stronger.
constexpr PhasedScore kPassedPawn[chess::kBoardSize] = {{0, 0}, {5, 12}, {8, 18}, {15, 35}, {30, 65}, {55, 110}, {0, 0}, {0, 0}};

int stepsFromStart(Color color, Square pawn) { return std::abs(pawn.rank() - chess::pawnStartRank(color)); }

/// The bits of the ranks in front of [square], as [color] advances.
unsigned ranksAhead(Color color, Square square) {
    constexpr unsigned kAllRanks = 0xFF;
    return color == Color::White ? (kAllRanks << (square.rank() + 1)) & kAllRanks : (1U << square.rank()) - 1U;
}

bool isPassed(Color color, Square pawn, const PositionSummary& summary) {
    const unsigned ahead = ranksAhead(color, pawn);
    for (int file = pawn.file() - 1; file <= pawn.file() + 1; ++file) {
        if ((summary.pawnRanks(chess::opposite(color), file) & ahead) != 0) return false;
    }
    return true;
}

template <typename ScoreOf>
PhasedScore sumOver(PieceKind kind, Color color, const PositionSummary& summary, ScoreOf&& scoreOf) {
    PhasedScore total;
    for (const PlacedPiece& placed : summary) {
        if (placed.piece.is(kind, color)) total += scoreOf(placed.square);
    }
    return total;
}

}  // namespace

PhasedScore PiecesTerm::scoreFor(Color color, const PositionSummary& summary) const {
    PhasedScore total;
    for (const PlacedPiece& placed : summary) {
        if (placed.piece.color != color) continue;
        const Score value = pieceValue(placed.piece.kind);
        total += {value, value};
        total += placementScore(placed.piece, placed.square);
    }
    return total;
}

PhasedScore BishopPairTerm::scoreFor(Color color, const PositionSummary& summary) const {
    return summary.bishopCount(color) >= 2 ? kBishopPair : PhasedScore{};
}

PhasedScore PawnStructureTerm::scoreFor(Color color, const PositionSummary& summary) const {
    PhasedScore total = sumOver(PieceKind::Pawn, color, summary, [&](Square pawn) {
        return isPassed(color, pawn, summary) ? kPassedPawn[stepsFromStart(color, pawn)] : PhasedScore{};
    });
    for (int file = 0; file < chess::kBoardSize; ++file) {
        const int pawns = std::popcount(summary.pawnRanks(color, file));
        if (pawns == 0) continue;
        total += kDoubledPawn * (pawns - 1);
        const bool hasNeighbours = (summary.pawnRanks(color, file - 1) | summary.pawnRanks(color, file + 1)) != 0;
        if (!hasNeighbours) total += kIsolatedPawn * pawns;
    }
    return total;
}

PhasedScore RookFileTerm::scoreFor(Color color, const PositionSummary& summary) const {
    return sumOver(PieceKind::Rook, color, summary, [&](Square rook) {
        if (summary.pawnRanks(color, rook.file()) != 0) return PhasedScore{};
        return summary.pawnRanks(chess::opposite(color), rook.file()) == 0 ? kOpenFile : kHalfOpenFile;
    });
}

PhasedScore KingShelterTerm::scoreFor(Color color, const PositionSummary& summary) const {
    const Square king = summary.kingSquare(color);
    const unsigned ahead = ranksAhead(color, king);
    PhasedScore total;
    const int first = std::max(king.file() - 1, 0);
    const int last = std::min(king.file() + 1, chess::kBoardSize - 1);
    for (int file = first; file <= last; ++file) {
        if ((summary.pawnRanks(color, file) & ahead) == 0) total += kMissingShelterPawn;
    }
    return total;
}

}  // namespace nightfile::engine
