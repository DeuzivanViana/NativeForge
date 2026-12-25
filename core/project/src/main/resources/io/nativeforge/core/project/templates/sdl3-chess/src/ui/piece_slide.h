#pragma once

#include <algorithm>
#include <chrono>

#include "chess/move.h"

namespace nightfile::ui {

/// A piece on its way from one square to another.
class PieceSlide {
public:
    explicit PieceSlide(chess::Move move) : move_(move) {}

    void advance(std::chrono::milliseconds elapsed) { elapsed_ += elapsed; }
    bool isDone() const { return elapsed_ >= kDuration; }
    chess::Move move() const { return move_; }

    /// From 0 to 1, slowing down at the end.
    float progress() const {
        const float time = std::min(std::chrono::duration<float>(elapsed_) / kDuration, 1.0F);
        const float remaining = 1 - time;
        return 1 - remaining * remaining * remaining;
    }

private:
    static constexpr std::chrono::milliseconds kDuration{190};

    chess::Move move_;
    std::chrono::milliseconds elapsed_{0};
};

}  // namespace nightfile::ui
