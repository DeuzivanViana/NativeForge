#include "engine/position_summary.h"

#include <algorithm>

namespace nightfile::engine {
namespace {

using chess::PieceKind;

constexpr int phaseWeight(PieceKind kind) {
    switch (kind) {
        case PieceKind::Knight:
        case PieceKind::Bishop: return 1;
        case PieceKind::Rook: return 2;
        case PieceKind::Queen: return 4;
        default: return 0;
    }
}

}  // namespace

PositionSummary::PositionSummary(const chess::Board& board)
    : kings_{board.kingSquare(chess::Color::White), board.kingSquare(chess::Color::Black)} {
    board.forEachPiece([this](chess::Square square, chess::Piece piece) {
        pieces_[pieceCount_++] = {square, piece};
        phase_ += phaseWeight(piece.kind);
        const int color = chess::indexOf(piece.color);
        if (piece.kind == PieceKind::Bishop) ++bishops_[color];
        if (piece.kind == PieceKind::Pawn) {
            pawnRanks_[color][square.file() + 1] |= static_cast<std::uint8_t>(1U << square.rank());
        }
    });
    phase_ = std::min(phase_, kFullPhase);  // promotions can add pieces
}

}  // namespace nightfile::engine
