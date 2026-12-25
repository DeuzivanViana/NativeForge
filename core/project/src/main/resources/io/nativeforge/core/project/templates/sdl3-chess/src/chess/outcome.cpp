#include "chess/outcome.h"

#include "chess/move_generator.h"

namespace nightfile::chess {
namespace {

constexpr int kFiftyMovesInPlies = 100;
constexpr int kRepetitionsForDraw = 3;

struct MaterialCount {
    int minorPieces = 0;
    int knights = 0;
    int others = 0;  // pawns, rooks and queens: any one of them is enough to mate
    int bishopsOnLight = 0;
    int bishopsOnDark = 0;
};

MaterialCount countMaterial(const Board& board, Color color) {
    MaterialCount count;
    board.forEachPiece([&](Square square, Piece piece) {
        if (piece.color != color || piece.kind == PieceKind::King) return;
        if (piece.kind == PieceKind::Knight) {
            ++count.knights;
            ++count.minorPieces;
        } else if (piece.kind == PieceKind::Bishop) {
            ++(square.isLight() ? count.bishopsOnLight : count.bishopsOnDark);
            ++count.minorPieces;
        } else {
            ++count.others;
        }
    });
    return count;
}

bool hasAtMostOneMinorPiece(const MaterialCount& count) { return count.others == 0 && count.minorPieces <= 1; }

}  // namespace

bool isMaterialInsufficient(const Board& board) {
    const MaterialCount white = countMaterial(board, Color::White);
    const MaterialCount black = countMaterial(board, Color::Black);
    if (white.others + black.others > 0) return false;
    if (white.minorPieces + black.minorPieces <= 1) return true;
    // Bishops that all run on one color cannot mate, however many there are.
    const bool onlyBishops = white.knights + black.knights == 0;
    const bool lightBishops = white.bishopsOnLight + black.bishopsOnLight > 0;
    const bool darkBishops = white.bishopsOnDark + black.bishopsOnDark > 0;
    return onlyBishops && !(lightBishops && darkBishops);
}

std::optional<Outcome> outcomeOnBoard(const GameRecord& game) {
    const Position& position = game.current();
    if (!hasLegalMove(position)) {
        if (position.isInCheck()) return Outcome{EndReason::Checkmate, opposite(position.sideToMove())};
        return Outcome{EndReason::Stalemate, std::nullopt};
    }
    if (isMaterialInsufficient(position.board())) return Outcome{EndReason::InsufficientMaterial, std::nullopt};
    if (game.repetitions() >= kRepetitionsForDraw) return Outcome{EndReason::ThreefoldRepetition, std::nullopt};
    if (position.state().halfmoveClock >= kFiftyMovesInPlies) return Outcome{EndReason::FiftyMoveRule, std::nullopt};
    return std::nullopt;
}

Outcome outcomeOnTimeout(const Board& board, Color loser) {
    const Color opponent = opposite(loser);
    if (hasAtMostOneMinorPiece(countMaterial(board, opponent))) {
        return {EndReason::TimeoutWithoutMaterial, std::nullopt};
    }
    return {EndReason::Timeout, opponent};
}

}  // namespace nightfile::chess
