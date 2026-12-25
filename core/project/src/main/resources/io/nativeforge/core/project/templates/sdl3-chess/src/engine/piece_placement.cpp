#include "engine/piece_placement.h"

#include <algorithm>
#include <array>

namespace nightfile::engine {
namespace {

using chess::Color;
using chess::kBoardSize;
using chess::PieceKind;
using chess::Square;

// Every rule below sees the board from White's side; Black's scores are the same, mirrored.

/// 0 at the edge of the board, 3 on the four central squares.
constexpr int centrality(int coordinate) { return std::min(coordinate, kBoardSize - 1 - coordinate); }
constexpr int centrality(Square square) { return std::min(centrality(square.file()), centrality(square.rank())); }

constexpr bool isCentralFile(int file) { return file == 3 || file == 4; }

constexpr PhasedScore pawnScore(Square square) {
    const int advance = square.rank() - 1;
    PhasedScore score{advance * 3, advance * 9};
    if (isCentralFile(square.file())) score += {advance * 10 - 14, 0};
    return score;
}

constexpr PhasedScore knightScore(Square square) {
    const int centre = centrality(square);
    PhasedScore score{centre * 16 - 28, centre * 12 - 22};
    if (square.rank() == 0) score += {-8, 0};
    return score;
}

constexpr PhasedScore bishopScore(Square square) {
    const int centre = centrality(square);
    PhasedScore score{centre * 7 - 8, centre * 6 - 8};
    if (square.rank() == 0) score += {-10, 0};
    return score;
}

constexpr PhasedScore rookScore(Square square) {
    constexpr int kSeventhRank = 6;
    PhasedScore score{centrality(square.file()) * 4 - 5, 0};
    if (square.rank() == kSeventhRank) score += {18, 20};
    return score;
}

constexpr PhasedScore queenScore(Square square) {
    const int centre = centrality(square);
    return {centre * 3 - 4, centre * 9 - 12};
}

constexpr PhasedScore kingScore(Square square) {
    const bool isCastled = square.rank() == 0 && (square.file() <= 2 || square.file() == 6);
    const int middlegame = isCastled ? 30 : -square.rank() * 28 - centrality(square.file()) * 8;
    return {middlegame, centrality(square) * 16 - 24};
}

constexpr PhasedScore scoreAsWhite(PieceKind kind, Square square) {
    switch (kind) {
        case PieceKind::Pawn: return pawnScore(square);
        case PieceKind::Knight: return knightScore(square);
        case PieceKind::Bishop: return bishopScore(square);
        case PieceKind::Rook: return rookScore(square);
        case PieceKind::Queen: return queenScore(square);
        case PieceKind::King: return kingScore(square);
        case PieceKind::None: break;
    }
    return {};
}

using SquareScores = std::array<PhasedScore, chess::kSquareCount>;
using PlacementTable = std::array<SquareScores, chess::kPieceKindCount>;

constexpr PlacementTable makeTable() {
    PlacementTable table{};
    for (int kind = 0; kind < chess::kPieceKindCount; ++kind) {
        for (int index = 0; index < chess::kSquareCount; ++index) {
            table[kind][index] = scoreAsWhite(static_cast<PieceKind>(kind), Square::fromIndex(index));
        }
    }
    return table;
}

constexpr PlacementTable kTable = makeTable();

constexpr Square mirrored(Square square) { return {square.file(), kBoardSize - 1 - square.rank()}; }

}  // namespace

PhasedScore placementScore(chess::Piece piece, Square square) {
    const Square asWhite = piece.color == Color::White ? square : mirrored(square);
    return kTable[chess::indexOf(piece.kind)][asWhite.index()];
}

}  // namespace nightfile::engine
