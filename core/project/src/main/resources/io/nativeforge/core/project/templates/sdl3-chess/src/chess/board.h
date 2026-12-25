#pragma once

#include <array>

#include "chess/piece.h"
#include "chess/square.h"

namespace nightfile::chess {

/// Where the pieces stand; it knows nothing about turns or rules.
class Board {
public:
    const Piece& at(Square square) const { return squares_[square.index()]; }
    bool isEmpty(Square square) const { return at(square).isEmpty(); }
    Square kingSquare(Color color) const { return kings_[indexOf(color)]; }

    void put(Square square, Piece piece) {
        squares_[square.index()] = piece;
        if (piece.kind == PieceKind::King) kings_[indexOf(piece.color)] = square;
    }
    void clear(Square square) { squares_[square.index()] = Piece{}; }

    /// Calls visit(square, piece) for every piece on the board.
    template <typename Visitor>
    void forEachPiece(Visitor&& visit) const {
        for (int index = 0; index < kSquareCount; ++index) {
            if (!squares_[index].isEmpty()) visit(Square::fromIndex(index), squares_[index]);
        }
    }

private:
    std::array<Piece, kSquareCount> squares_{};
    std::array<Square, kColorCount> kings_{};
};

}  // namespace nightfile::chess
