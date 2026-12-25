#pragma once

#include <vector>

#include "chess/position.h"

namespace nightfile::chess {

/// The moves of a game and every position they led to.
class GameRecord {
public:
    explicit GameRecord(const Position& start = Position::initial()) : positions_{start} {}

    const Position& current() const { return positions_.back(); }
    /// The position after [ply] moves; 0 is the start.
    const Position& positionAt(int ply) const { return positions_[static_cast<std::size_t>(ply)]; }
    const MoveList& moves() const { return moves_; }
    int plyCount() const { return static_cast<int>(moves_.size()); }

    void add(Move move) {
        positions_.push_back(current().after(move));
        moves_.push_back(move);
    }

    /// Goes back to the position after [ply] moves.
    void truncate(int ply) {
        moves_.erase(moves_.begin() + ply, moves_.end());
        positions_.erase(positions_.begin() + ply + 1, positions_.end());
    }

    /// How many times the current position has been on the board, now included.
    int repetitions() const;

    /// Keys of every position so far, oldest first, for finding repetitions in a search.
    std::vector<zobrist::Key> keys() const;

private:
    std::vector<Position> positions_;
    MoveList moves_;
};

}  // namespace nightfile::chess
