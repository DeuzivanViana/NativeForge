#include "chess/zobrist.h"

#include <array>

namespace nightfile::chess::zobrist {
namespace {

/// SplitMix64: small, well mixed and the same on every run, which keeps games reproducible.
class KeyGenerator {
public:
    constexpr Key next() {
        state_ += 0x9E3779B97F4A7C15ULL;
        Key mixed = state_;
        mixed = (mixed ^ (mixed >> 30)) * 0xBF58476D1CE4E5B9ULL;
        mixed = (mixed ^ (mixed >> 27)) * 0x94D049BB133111EBULL;
        return mixed ^ (mixed >> 31);
    }

private:
    Key state_ = 0;
};

struct Keys {
    std::array<std::array<std::array<Key, kSquareCount>, kPieceKindCount>, kColorCount> pieces{};
    std::array<Key, CastlingRights::kCombinations> castling{};
    std::array<Key, kBoardSize> enPassantFiles{};
    Key blackToMove = 0;
};

constexpr Keys makeKeys() {
    KeyGenerator generator;
    Keys keys;
    for (auto& ofColor : keys.pieces) {
        for (auto& ofKind : ofColor) {
            for (Key& key : ofKind) key = generator.next();
        }
    }
    for (Key& key : keys.castling) key = generator.next();
    for (Key& key : keys.enPassantFiles) key = generator.next();
    keys.blackToMove = generator.next();
    return keys;
}

constexpr Keys kKeys = makeKeys();

}  // namespace

Key piece(Piece piece, Square square) { return kKeys.pieces[indexOf(piece.color)][indexOf(piece.kind)][square.index()]; }
Key castling(CastlingRights rights) { return kKeys.castling[rights.index()]; }
Key enPassant(Square target) { return kKeys.enPassantFiles[target.file()]; }
Key blackToMove() { return kKeys.blackToMove; }

}  // namespace nightfile::chess::zobrist
