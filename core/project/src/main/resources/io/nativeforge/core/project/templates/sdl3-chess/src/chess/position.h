#pragma once

#include <optional>

#include "chess/board.h"
#include "chess/castling_rights.h"
#include "chess/move.h"
#include "chess/zobrist.h"

namespace nightfile::chess {

/// Everything besides the pieces that decides which moves are legal.
struct PositionState {
    Color sideToMove = Color::White;
    CastlingRights castling;
    std::optional<Square> enPassantTarget;
    int halfmoveClock = 0;  ///< Moves by either side since the last capture or pawn move.
    int fullmoveNumber = 1;
};

/// A chess position. It never changes: after() returns the next one, so past positions stay valid.
class Position {
public:
    Position(const Board& board, const PositionState& state);

    static Position initial();

    const Board& board() const { return board_; }
    Color sideToMove() const { return state_.sideToMove; }
    const PositionState& state() const { return state_; }
    zobrist::Key key() const { return key_; }

    bool isInCheck() const { return isInCheck(sideToMove()); }
    bool isInCheck(Color color) const;

    bool isCapture(Move move) const;
    bool isEnPassant(Move move) const;
    bool isCastling(Move move) const;
    /// What [move] takes; the default Piece when it takes nothing.
    Piece capturedBy(Move move) const;

    /// The position after [move], which must be at least pseudo-legal.
    Position after(Move move) const;
    /// The same position with the turn passed. Not a legal move: the search uses it to measure threats.
    Position afterPass() const;

private:
    void putPiece(Square square, Piece piece);
    void removePiece(Square square);
    void moveRookOfCastling(Move move);
    void setCastling(CastlingRights rights);
    void setEnPassantTarget(std::optional<Square> target);
    void passTurn();

    Board board_;
    PositionState state_;
    zobrist::Key key_ = 0;
};

}  // namespace nightfile::chess
