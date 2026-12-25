#pragma once

#include <atomic>
#include <mutex>
#include <optional>
#include <thread>

#include "engine/difficulty.h"
#include "engine/move_chooser.h"
#include "engine/search.h"
#include "game/move_advisor.h"

namespace nightfile::engine {

/// Runs the search on its own thread, so the screen never waits for the CPU.
class EngineAdvisor final : public game::MoveAdvisor {
public:
    explicit EngineAdvisor(std::uint32_t seed);
    ~EngineAdvisor() override;

    EngineAdvisor(const EngineAdvisor&) = delete;
    EngineAdvisor& operator=(const EngineAdvisor&) = delete;

    void start(const chess::GameRecord& game, int level, std::optional<game::TimeBudget> budget) override;
    std::optional<chess::Move> takeMove() override;
    void cancel() override;

private:
    void think(const chess::GameRecord& game, const Difficulty& difficulty, const SearchLimits& limits);

    Search search_;
    MoveChooser chooser_;

    std::thread worker_;
    std::atomic<bool> stopRequested_{false};
    std::mutex answerMutex_;
    std::optional<chess::Move> answer_;  // guarded by answerMutex_
};

}  // namespace nightfile::engine
