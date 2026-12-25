#include "chess/position.h"

#include <cstdlib>

#include "chess/attacks.h"

namespace nightfile::chess {
namespace {

zobrist::Key keyOf(const Board& board, const PositionState& state) {
    zobrist::Key key = zobrist::castling(state.castling);
    board.forEachPiece([&](Square square, Piece piece) { key ^= zobrist::piece(piece, square); });
    if (state.enPassantTarget) key ^= zobrist::enPassant(*state.enPassantTarget);
    if (state.sideToMove == Color::Black) key ^= zobrist::blackToMove();
    return key;
}

bool isDoublePawnStep(Piece moved, Move move) {
    return moved.kind == PieceKind::Pawn && std::abs(move.to.rank() - move.from.rank()) == 2;
}

/// The target counts only when an enemy pawn stands beside [pawn]: otherwise two equal positions would
/// have different keys, and repetitions would be missed.
std::optional<Square> enPassantTargetBehind(const Board& board, Square pawn, Color color) {
    for (const int side : {-1, 1}) {
        const auto neighbour = pawn.shifted({side, 0});
        if (neighbour && board.at(*neighbour).is(PieceKind::Pawn, opposite(color))) {
            return pawn.shifted({0, -forwardStep(color)});
        }
    }
    return std::nullopt;
}

constexpr Square squareOfPawnTakenEnPassant(Move move) { return {move.to.file(), move.from.rank()}; }

}  // namespace

Position::Position(const Board& board, const PositionState& state)
    : board_(board), state_(state), key_(keyOf(board, state)) {}

Position Position::initial() {
    constexpr std::array<PieceKind, kBoardSize> kBackRank{
        PieceKind::Rook, PieceKind::Knight, PieceKind::Bishop, PieceKind::Queen,
        PieceKind::King, PieceKind::Bishop, PieceKind::Knight, PieceKind::Rook,
    };
    Board board;
    PositionState state;
    for (const Color color : {Color::White, Color::Black}) {
        for (int file = 0; file < kBoardSize; ++file) {
            board.put({file, homeRank(color)}, {kBackRank[file], color});
            board.put({file, pawnStartRank(color)}, {PieceKind::Pawn, color});
        }
        for (const CastlingLane& lane : kCastlingLanes) state.castling.grant(color, lane.side);
    }
    return {board, state};
}

bool Position::isInCheck(Color color) const { return isAttacked(board_, board_.kingSquare(color), opposite(color)); }

bool Position::isEnPassant(Move move) const {
    return state_.enPassantTarget == move.to && board_.at(move.from).kind == PieceKind::Pawn &&
           move.from.file() != move.to.file();
}

bool Position::isCapture(Move move) const { return !capturedBy(move).isEmpty(); }

bool Position::isCastling(Move move) const {
    return board_.at(move.from).kind == PieceKind::King && std::abs(move.to.file() - move.from.file()) == 2;
}

Piece Position::capturedBy(Move move) const {
    return board_.at(isEnPassant(move) ? squareOfPawnTakenEnPassant(move) : move.to);
}

Position Position::after(Move move) const {
    const Piece moved = board_.at(move.from);
    const bool resetsClock = moved.kind == PieceKind::Pawn || isCapture(move);

    Position next = *this;
    if (isEnPassant(move)) next.removePiece(squareOfPawnTakenEnPassant(move));
    if (isCastling(move)) next.moveRookOfCastling(move);
    next.removePiece(move.from);
    next.removePiece(move.to);
    next.putPiece(move.to, move.isPromotion() ? Piece{move.promotion, moved.color} : moved);

    CastlingRights rights = state_.castling;
    rights.squareTouched(move.from);
    rights.squareTouched(move.to);
    next.setCastling(rights);
    next.setEnPassantTarget(isDoublePawnStep(moved, move) ? enPassantTargetBehind(next.board_, move.to, moved.color)
                                                         : std::nullopt);
    next.state_.halfmoveClock = resetsClock ? 0 : state_.halfmoveClock + 1;
    if (moved.color == Color::Black) ++next.state_.fullmoveNumber;
    next.passTurn();
    return next;
}

Position Position::afterPass() const {
    Position next = *this;
    next.setEnPassantTarget(std::nullopt);
    next.passTurn();
    return next;
}

void Position::putPiece(Square square, Piece piece) {
    board_.put(square, piece);
    key_ ^= zobrist::piece(piece, square);
}

void Position::removePiece(Square square) {
    const Piece piece = board_.at(square);
    if (piece.isEmpty()) return;
    key_ ^= zobrist::piece(piece, square);
    board_.clear(square);
}

void Position::moveRookOfCastling(Move move) {
    for (const CastlingLane& lane : kCastlingLanes) {
        if (lane.kingTo != move.to.file()) continue;
        const Square from{lane.rookFrom, move.from.rank()};
        const Piece rook = board_.at(from);
        removePiece(from);
        putPiece({lane.rookTo, move.from.rank()}, rook);
    }
}

void Position::setCastling(CastlingRights rights) {
    key_ ^= zobrist::castling(state_.castling) ^ zobrist::castling(rights);
    state_.castling = rights;
}

void Position::setEnPassantTarget(std::optional<Square> target) {
    if (state_.enPassantTarget) key_ ^= zobrist::enPassant(*state_.enPassantTarget);
    if (target) key_ ^= zobrist::enPassant(*target);
    state_.enPassantTarget = target;
}

void Position::passTurn() {
    state_.sideToMove = opposite(state_.sideToMove);
    key_ ^= zobrist::blackToMove();
}

}  // namespace nightfile::chess
