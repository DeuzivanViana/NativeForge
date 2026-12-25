#pragma once

#include <array>
#include <cstdint>

#include "chess/board.h"

namespace nightfile::engine {

struct PlacedPiece {
    chess::Square square;
    chess::Piece piece;
};

/// Facts about a board that several evaluation terms need, gathered in one pass.
class PositionSummary {
public:
    static constexpr int kFullPhase = 24;

    explicit PositionSummary(const chess::Board& board);

    const PlacedPiece* begin() const { return pieces_.data(); }
    const PlacedPiece* end() const { return pieces_.data() + pieceCount_; }

    chess::Square kingSquare(chess::Color color) const { return kings_[chess::indexOf(color)]; }
    int bishopCount(chess::Color color) const { return bishops_[chess::indexOf(color)]; }

    /// The ranks with a pawn of [color] on [file], one bit each; no bits outside the board.
    std::uint8_t pawnRanks(chess::Color color, int file) const { return pawnRanks_[chess::indexOf(color)][file + 1]; }

    /// From kFullPhase with every piece on the board down to 0 with kings and pawns only.
    int phase() const { return phase_; }

private:
    std::array<PlacedPiece, chess::kSquareCount> pieces_{};
    int pieceCount_ = 0;
    std::array<chess::Square, chess::kColorCount> kings_{};
    std::array<int, chess::kColorCount> bishops_{};
    // An empty file at each side spares the terms the edge of the board.
    std::array<std::array<std::uint8_t, chess::kBoardSize + 2>, chess::kColorCount> pawnRanks_{};
    int phase_ = 0;
};

}  // namespace nightfile::engine
