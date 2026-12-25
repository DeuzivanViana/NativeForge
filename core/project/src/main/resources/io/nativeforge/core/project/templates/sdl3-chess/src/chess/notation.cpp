#include "chess/notation.h"

#include <cctype>

#include "chess/move_generator.h"
#include "chess/piece_letters.h"

namespace nightfile::chess {
namespace {

/// The file, rank or both that tell this piece from others of its kind that could go to the same square.
std::string originHint(const Position& position, Move move) {
    const Piece moved = position.board().at(move.from);
    bool ambiguous = false, sharesFile = false, sharesRank = false;
    for (const Move other : legalMoves(position)) {
        if (other.to != move.to || other.from == move.from || position.board().at(other.from) != moved) continue;
        ambiguous = true;
        sharesFile |= other.from.file() == move.from.file();
        sharesRank |= other.from.rank() == move.from.rank();
    }
    if (!ambiguous) return "";
    if (!sharesFile) return {fileLetter(move.from.file())};
    if (!sharesRank) return {rankDigit(move.from.rank())};
    return toString(move.from);
}

std::string pawnMove(const Position& position, Move move) {
    std::string text;
    if (position.isCapture(move)) text = {fileLetter(move.from.file()), 'x'};
    text += toString(move.to);
    if (move.isPromotion()) text += {'=', letterOf(move.promotion)};
    return text;
}

std::string pieceMove(const Position& position, Move move) {
    std::string text{letterOf(position.board().at(move.from).kind)};
    text += originHint(position, move);
    if (position.isCapture(move)) text += 'x';
    return text + toString(move.to);
}

std::string withoutCheckMark(const Position& position, Move move) {
    if (position.isCastling(move)) return move.to.file() > move.from.file() ? "O-O" : "O-O-O";
    const bool isPawn = position.board().at(move.from).kind == PieceKind::Pawn;
    return isPawn ? pawnMove(position, move) : pieceMove(position, move);
}

std::string checkMark(const Position& next) {
    if (!next.isInCheck()) return "";
    return hasLegalMove(next) ? "+" : "#";
}

}  // namespace

std::string toSan(const Position& position, Move move) {
    return withoutCheckMark(position, move) + checkMark(position.after(move));
}

std::string toCoordinates(Move move) {
    std::string text = toString(move.from) + toString(move.to);
    if (move.isPromotion()) text += static_cast<char>(std::tolower(static_cast<unsigned char>(letterOf(move.promotion))));
    return text;
}

std::optional<Move> parseCoordinates(std::string_view text) {
    if (text.size() != 4 && text.size() != 5) return std::nullopt;
    const auto from = parseSquare(text.substr(0, 2));
    const auto to = parseSquare(text.substr(2, 2));
    if (!from || !to) return std::nullopt;
    if (text.size() == 4) return Move{*from, *to};
    const auto promotion = pieceKindOf(static_cast<char>(std::toupper(static_cast<unsigned char>(text[4]))));
    if (!promotion) return std::nullopt;
    return Move{*from, *to, *promotion};
}

}  // namespace nightfile::chess
