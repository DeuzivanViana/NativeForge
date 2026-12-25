#pragma once

#include <cstdint>

namespace nightfile::chess {

enum class Color : std::uint8_t { White, Black };

constexpr Color opposite(Color color) { return color == Color::White ? Color::Black : Color::White; }

enum class PieceKind : std::uint8_t { None, Pawn, Knight, Bishop, Rook, Queen, King };

inline constexpr int kPieceKindCount = 7;
inline constexpr int kColorCount = 2;

/// What stands on a square. An empty square holds the default Piece.
struct Piece {
    PieceKind kind = PieceKind::None;
    Color color = Color::White;

    constexpr bool isEmpty() const { return kind == PieceKind::None; }
    constexpr bool is(PieceKind otherKind, Color otherColor) const { return kind == otherKind && color == otherColor; }
    constexpr bool belongsTo(Color owner) const { return !isEmpty() && color == owner; }

    constexpr bool operator==(const Piece&) const = default;
};

constexpr int indexOf(PieceKind kind) { return static_cast<int>(kind); }
constexpr int indexOf(Color color) { return static_cast<int>(color); }

}  // namespace nightfile::chess
