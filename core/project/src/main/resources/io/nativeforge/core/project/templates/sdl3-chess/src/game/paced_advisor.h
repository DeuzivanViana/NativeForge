#pragma once

#include <algorithm>
#include <chrono>
#include <functional>
#include <utility>

#include "game/move_advisor.h"

namespace nightfile::game {

/// Makes a fast advisor take at least a moment, so its moves can be followed. It wraps any other advisor,
/// which needs no change.
class PacedAdvisor final : public MoveAdvisor {
public:
    using TimeSource = std::function<std::chrono::steady_clock::time_point()>;

    PacedAdvisor(MoveAdvisor& wrapped, std::chrono::milliseconds shortestThought, TimeSource now)
        : wrapped_(wrapped), shortestThought_(shortestThought), now_(std::move(now)) {}

    void start(const chess::GameRecord& game, int level, std::optional<TimeBudget> budget) override {
        readyAt_ = now_() + paceFor(budget);
        wrapped_.start(game, level, budget);
    }
    std::optional<chess::Move> takeMove() override { return now_() < readyAt_ ? std::nullopt : wrapped_.takeMove(); }
    void cancel() override { wrapped_.cancel(); }

private:
    /// Short of time, playing on matters more than being easy to follow.
    std::chrono::milliseconds paceFor(const std::optional<TimeBudget>& budget) const {
        constexpr int kMovesToKeepTimeFor = 40;
        return budget ? std::min(shortestThought_, budget->remaining / kMovesToKeepTimeFor) : shortestThought_;
    }

    MoveAdvisor& wrapped_;
    std::chrono::milliseconds shortestThought_;
    TimeSource now_;
    std::chrono::steady_clock::time_point readyAt_;
};

}  // namespace nightfile::game
