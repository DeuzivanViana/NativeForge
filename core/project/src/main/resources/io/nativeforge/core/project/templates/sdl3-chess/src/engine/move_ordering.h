#pragma once

#include <array>
#include <optional>

#include "chess/position.h"
#include "engine/score.h"

namespace nightfile::engine {

/// Puts the moves most likely to be best first, which is what lets alpha-beta skip most of the others.
class MoveOrdering {
public:
    void sort(chess::MoveList& moves, const chess::Position& position, std::optional<chess::Move> bestBefore, int ply) const;

    /// Learns from a quiet move that refuted the opponent's last one.
    void rememberRefutation(const chess::Position& position, chess::Move move, int depth, int ply);

    void clear();

private:
    static constexpr int kKillersPerPly = 2;

    int priorityOf(chess::Move move, const chess::Position& position, std::optional<chess::Move> bestBefore, int ply) const;

    std::array<std::array<chess::Move, kKillersPerPly>, kMaxPly> killers_{};
    std::array<std::array<std::array<int, chess::kSquareCount>, chess::kPieceKindCount>, chess::kColorCount> history_{};
};

}  // namespace nightfile::engine
