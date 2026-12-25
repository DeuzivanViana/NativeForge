#pragma once

#include <cstdint>

#include "chess/piece.h"
#include "chess/square.h"

namespace nightfile::chess {

enum class CastlingSide : std::uint8_t { King, Queen };

inline constexpr int kKingStartFile = 4;

/// The files castling uses on one side of the board.
struct CastlingLane {
    CastlingSide side;
    int rookFrom;
    int rookTo;
    int kingTo;
};

inline constexpr CastlingLane kCastlingLanes[] = {
    {CastlingSide::King, 7, 5, 6},
    {CastlingSide::Queen, 0, 3, 2},
};

/// Which castlings neither the king nor the rook has given up by moving.
class CastlingRights {
public:
    static constexpr int kCombinations = 16;

    constexpr bool has(Color color, CastlingSide side) const { return (bits_ & bit(color, side)) != 0; }
    constexpr void grant(Color color, CastlingSide side) { bits_ |= bit(color, side); }
    constexpr void revoke(Color color, CastlingSide side) { bits_ &= static_cast<std::uint8_t>(~bit(color, side)); }

    /// A move from or to a king's or rook's first square ends the castlings that need it.
    constexpr void squareTouched(Square square) {
        for (const Color color : {Color::White, Color::Black}) {
            if (square.rank() != homeRank(color)) continue;
            for (const CastlingLane& lane : kCastlingLanes) {
                if (square.file() == lane.rookFrom || square.file() == kKingStartFile) revoke(color, lane.side);
            }
        }
    }

    constexpr int index() const { return bits_; }
    constexpr bool operator==(const CastlingRights&) const = default;

private:
    static constexpr std::uint8_t bit(Color color, CastlingSide side) {
        return static_cast<std::uint8_t>(1U << (indexOf(color) * 2 + static_cast<int>(side)));
    }

    std::uint8_t bits_ = 0;
};

}  // namespace nightfile::chess
