#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "chess/piece.h"

namespace nightfile::chess {

inline constexpr int kBoardSize = 8;
inline constexpr int kSquareCount = kBoardSize * kBoardSize;

/// A step on the board, in files and ranks.
struct Offset {
    int file;
    int rank;
};

/// One of the 64 squares: a1 is 0, h1 is 7 and h8 is 63.
class Square {
public:
    constexpr Square() = default;
    constexpr Square(int file, int rank) : index_(static_cast<std::uint8_t>(rank * kBoardSize + file)) {}

    static constexpr Square fromIndex(int index) { return Square(index % kBoardSize, index / kBoardSize); }

    constexpr int file() const { return index_ % kBoardSize; }
    constexpr int rank() const { return index_ / kBoardSize; }
    constexpr int index() const { return index_; }
    constexpr bool isLight() const { return (file() + rank()) % 2 != 0; }

    /// The square one step away, or nothing past the edge of the board.
    constexpr std::optional<Square> shifted(Offset step) const {
        const int newFile = file() + step.file;
        const int newRank = rank() + step.rank;
        if (newFile < 0 || newFile >= kBoardSize || newRank < 0 || newRank >= kBoardSize) return std::nullopt;
        return Square(newFile, newRank);
    }

    constexpr bool operator==(const Square&) const = default;

private:
    std::uint8_t index_ = 0;
};

constexpr char fileLetter(int file) { return static_cast<char>('a' + file); }
constexpr char rankDigit(int rank) { return static_cast<char>('1' + rank); }

inline std::string toString(Square square) { return {fileLetter(square.file()), rankDigit(square.rank())}; }

constexpr std::optional<Square> parseSquare(std::string_view text) {
    if (text.size() != 2 || text[0] < 'a' || text[0] > 'h' || text[1] < '1' || text[1] > '8') return std::nullopt;
    return Square(text[0] - 'a', text[1] - '1');
}

// Ranks as each player counts them: the first one is where their pieces start.
constexpr int homeRank(Color color) { return color == Color::White ? 0 : kBoardSize - 1; }
constexpr int lastRank(Color color) { return homeRank(opposite(color)); }
constexpr int forwardStep(Color color) { return color == Color::White ? 1 : -1; }
constexpr int pawnStartRank(Color color) { return homeRank(color) + forwardStep(color); }

}  // namespace nightfile::chess
