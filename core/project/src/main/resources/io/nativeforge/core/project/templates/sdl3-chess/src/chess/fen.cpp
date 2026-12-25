#include "chess/fen.h"

#include <cctype>
#include <sstream>

#include "chess/piece_letters.h"

namespace nightfile::chess {
namespace {

std::optional<Piece> parsePiece(char symbol) {
    const auto letter = static_cast<unsigned char>(symbol);
    const auto kind = pieceKindOf(static_cast<char>(std::toupper(letter)));
    if (!kind) return std::nullopt;
    return Piece{*kind, std::isupper(letter) ? Color::White : Color::Black};
}

char toSymbol(Piece piece) {
    const char letter = letterOf(piece.kind);
    return piece.color == Color::White ? letter : static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
}

bool hasOneKingEach(const Board& board) {
    int kings[kColorCount] = {};
    board.forEachPiece([&](Square, Piece piece) {
        if (piece.kind == PieceKind::King) ++kings[indexOf(piece.color)];
    });
    return kings[0] == 1 && kings[1] == 1;
}

std::optional<Board> parseBoard(std::string_view text) {
    Board board;
    int file = 0;
    int rank = kBoardSize - 1;
    for (const char symbol : text) {
        if (symbol == '/') {
            if (file != kBoardSize || rank == 0) return std::nullopt;
            file = 0;
            --rank;
        } else if (symbol >= '1' && symbol <= '8') {
            file += symbol - '0';
        } else {
            const auto piece = parsePiece(symbol);
            if (!piece || file >= kBoardSize) return std::nullopt;
            board.put({file++, rank}, *piece);
        }
        if (file > kBoardSize) return std::nullopt;
    }
    if (rank != 0 || file != kBoardSize || !hasOneKingEach(board)) return std::nullopt;
    return board;
}

std::optional<CastlingRights> parseCastling(std::string_view text) {
    CastlingRights rights;
    if (text == "-") return rights;
    for (const char symbol : text) {
        switch (symbol) {
            case 'K': rights.grant(Color::White, CastlingSide::King); break;
            case 'Q': rights.grant(Color::White, CastlingSide::Queen); break;
            case 'k': rights.grant(Color::Black, CastlingSide::King); break;
            case 'q': rights.grant(Color::Black, CastlingSide::Queen); break;
            default: return std::nullopt;
        }
    }
    return rights;
}

std::string boardToString(const Board& board) {
    std::string text;
    for (int rank = kBoardSize - 1; rank >= 0; --rank) {
        int empty = 0;
        const auto flushEmpty = [&] {
            if (empty > 0) text += static_cast<char>('0' + empty);
            empty = 0;
        };
        for (int file = 0; file < kBoardSize; ++file) {
            const Piece piece = board.at({file, rank});
            if (piece.isEmpty()) {
                ++empty;
                continue;
            }
            flushEmpty();
            text += toSymbol(piece);
        }
        flushEmpty();
        if (rank > 0) text += '/';
    }
    return text;
}

std::string castlingToString(CastlingRights rights) {
    std::string text;
    if (rights.has(Color::White, CastlingSide::King)) text += 'K';
    if (rights.has(Color::White, CastlingSide::Queen)) text += 'Q';
    if (rights.has(Color::Black, CastlingSide::King)) text += 'k';
    if (rights.has(Color::Black, CastlingSide::Queen)) text += 'q';
    return text.empty() ? "-" : text;
}

}  // namespace

std::optional<Position> parseFen(std::string_view text) {
    std::istringstream fields{std::string(text)};
    std::string pieces, side, castling, enPassant;
    PositionState state;
    if (!(fields >> pieces >> side >> castling >> enPassant)) return std::nullopt;
    if (!(fields >> state.halfmoveClock >> state.fullmoveNumber)) {
        state.halfmoveClock = 0;
        state.fullmoveNumber = 1;
    }

    const auto board = parseBoard(pieces);
    const auto rights = parseCastling(castling);
    if (!board || !rights || (side != "w" && side != "b")) return std::nullopt;
    state.sideToMove = side == "w" ? Color::White : Color::Black;
    state.castling = *rights;
    if (enPassant != "-") {
        state.enPassantTarget = parseSquare(enPassant);
        if (!state.enPassantTarget) return std::nullopt;
    }
    return Position(*board, state);
}

std::string toFen(const Position& position) {
    const PositionState& state = position.state();
    std::ostringstream text;
    text << boardToString(position.board()) << (state.sideToMove == Color::White ? " w " : " b ")
         << castlingToString(state.castling) << ' '
         << (state.enPassantTarget ? toString(*state.enPassantTarget) : "-") << ' ' << state.halfmoveClock << ' '
         << state.fullmoveNumber;
    return text.str();
}

}  // namespace nightfile::chess
