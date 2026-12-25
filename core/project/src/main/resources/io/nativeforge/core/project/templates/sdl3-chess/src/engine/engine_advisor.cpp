#include "engine/engine_advisor.h"

#include <algorithm>
#include <utility>

namespace nightfile::engine {
namespace {

using std::chrono::milliseconds;

constexpr int kMovesToPlanFor = 30;
constexpr milliseconds kShortestThought{20};

/// Spends a slice of the clock, never more than the level allows.
milliseconds thinkingTime(milliseconds levelTime, const std::optional<game::TimeBudget>& budget) {
    if (!budget) return levelTime;
    const milliseconds slice = budget->remaining / kMovesToPlanFor + budget->increment / 2;
    const milliseconds affordable = std::min(slice, budget->remaining / 2);
    return std::clamp(affordable, kShortestThought, levelTime);
}

const Difficulty& difficultyAt(int level) {
    const auto all = difficulties();
    return all[static_cast<std::size_t>(std::clamp(level, 0, static_cast<int>(all.size()) - 1))];
}

}  // namespace

EngineAdvisor::EngineAdvisor(std::uint32_t seed) : search_(makeStandardEvaluator()), chooser_(seed) {}

EngineAdvisor::~EngineAdvisor() { cancel(); }

void EngineAdvisor::start(const chess::GameRecord& game, int level, std::optional<game::TimeBudget> budget) {
    cancel();
    const Difficulty& difficulty = difficultyAt(level);
    SearchLimits limits = difficulty.limits;
    limits.time = thinkingTime(limits.time, budget);
    worker_ = std::thread([this, game, &difficulty, limits] { think(game, difficulty, limits); });
}

std::optional<chess::Move> EngineAdvisor::takeMove() {
    const std::lock_guard lock(answerMutex_);
    return std::exchange(answer_, std::nullopt);
}

void EngineAdvisor::cancel() {
    stopRequested_ = true;
    if (worker_.joinable()) worker_.join();
    stopRequested_ = false;
    answer_.reset();  // the worker has ended: nobody else uses it
}

void EngineAdvisor::think(const chess::GameRecord& game, const Difficulty& difficulty, const SearchLimits& limits) {
    const SearchResult result = search_.run(game, limits, stopRequested_);
    const chess::Move move = chooser_.choose(result.moves, difficulty.judgementError);
    const std::lock_guard lock(answerMutex_);
    answer_ = move;
}

}  // namespace nightfile::engine
