#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <vector>

#include "chess/game_record.h"
#include "engine/evaluator.h"
#include "engine/move_ordering.h"
#include "engine/transposition_table.h"

namespace nightfile::engine {

struct SearchLimits {
    int depth = kMaxPly / 2;
    std::chrono::milliseconds time{1000};
    /// Scores every move exactly instead of only the best one: slower, but needed to pick a weaker move.
    bool scoresEveryMove = false;
};

struct ScoredMove {
    chess::Move move;
    Score score = 0;
};

struct SearchResult {
    std::vector<ScoredMove> moves;  ///< Best first; only the first score is exact unless every move was scored.
    int depth = 0;                  ///< The last depth searched completely.
    std::uint64_t nodes = 0;
};

/// Alpha-beta search with iterative deepening: it searches one move deep, then two, and so on until a limit,
/// and always has the answer of the last complete depth.
class Search {
public:
    explicit Search(Evaluator evaluator) : evaluator_(std::move(evaluator)) {}

    /// Blocks until a limit or until [stopRequested] is set by another thread. The game must have a legal move.
    SearchResult run(const chess::GameRecord& game, const SearchLimits& limits, const std::atomic<bool>& stopRequested);

private:
    struct Window {
        Score alpha;
        Score beta;
        Window forOpponent() const { return {-beta, -alpha}; }
    };

    void prepare(const chess::GameRecord& game, const SearchLimits& limits, const std::atomic<bool>& stopRequested);
    /// One pass over the moves at the root; false when it was interrupted.
    bool searchRoot(const chess::Position& position, int depth, bool scoresEveryMove, std::vector<ScoredMove>& moves);
    Score searchPosition(const chess::Position& position, int depth, int ply, Window window, bool mayPass = true);
    Score searchMoves(const chess::Position& position, int depth, int ply, Window window, bool inCheck);
    Score searchMove(const chess::Position& next, int depth, int ply, Window window, int reduction, bool isFirst);
    /// Follows captures until the position is quiet, so the score is not taken in the middle of an exchange.
    Score searchCaptures(const chess::Position& position, int ply, Window window);
    bool passingIsEnough(const chess::Position& position, int depth, int ply, Score beta);

    bool isRepetition(const chess::Position& position) const;
    bool shouldStop();

    Evaluator evaluator_;
    TranspositionTable table_;
    MoveOrdering ordering_;

    std::vector<chess::zobrist::Key> line_;  // keys of the game and of the moves being tried
    std::chrono::steady_clock::time_point deadline_;
    const std::atomic<bool>* stopRequested_ = nullptr;
    std::uint64_t nodes_ = 0;
    bool stopped_ = false;
};

}  // namespace nightfile::engine
