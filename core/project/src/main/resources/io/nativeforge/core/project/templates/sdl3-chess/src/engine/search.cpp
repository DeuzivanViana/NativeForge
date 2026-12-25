#include "engine/search.h"

#include <algorithm>
#include <functional>

#include "chess/move_generator.h"
#include "engine/evaluation_terms.h"

namespace nightfile::engine {
namespace {

using chess::Move;
using chess::MoveList;
using chess::Position;

constexpr std::uint64_t kNodesBetweenTimeChecks = 1024;
constexpr int kFiftyMovesInPlies = 100;

constexpr int kPassReduction = 3;       // depth given up when testing whether passing is already enough
constexpr int kMinDepthToPass = 3;
constexpr int kMinDepthToReduce = 3;    // late quiet moves are first tried one move less deep
constexpr int kMovesBeforeReducing = 4;
constexpr Score kCaptureMargin = 200;   // what a capture may gain in position besides the piece

// Mate scores count moves from the root, but a stored position can be met at another distance from it.
Score toStored(Score score, int ply) {
    if (!isMateScore(score)) return score;
    return score > 0 ? score + ply : score - ply;
}
Score fromStored(Score score, int ply) {
    if (!isMateScore(score)) return score;
    return score > 0 ? score - ply : score + ply;
}

/// With only pawns left, having to move can be a disadvantage, and passing proves nothing.
bool hasPiecesBesidesPawns(const Position& position) {
    bool found = false;
    position.board().forEachPiece([&](chess::Square, chess::Piece piece) {
        found |= piece.color == position.sideToMove() && piece.kind != chess::PieceKind::Pawn &&
                 piece.kind != chess::PieceKind::King;
    });
    return found;
}

bool isQuiet(const Position& position, Move move) { return !position.isCapture(move) && !move.isPromotion(); }

void sortByScore(std::vector<ScoredMove>& moves) {
    std::ranges::stable_sort(moves, std::ranges::greater{}, &ScoredMove::score);
}

}  // namespace

SearchResult Search::run(const chess::GameRecord& game, const SearchLimits& limits, const std::atomic<bool>& stopRequested) {
    prepare(game, limits, stopRequested);
    const Position& root = game.current();

    MoveList legal = chess::legalMoves(root);
    ordering_.sort(legal, root, std::nullopt, 0);
    SearchResult result;
    for (const Move move : legal) result.moves.push_back({move, kDraw});

    const bool hasChoice = legal.size() > 1;
    for (int depth = 1; hasChoice && depth <= limits.depth; ++depth) {
        std::vector<ScoredMove> moves = result.moves;
        if (!searchRoot(root, depth, limits.scoresEveryMove, moves)) break;
        result.moves = std::move(moves);
        result.depth = depth;
        if (isMateScore(result.moves.front().score)) break;
    }
    result.nodes = nodes_;
    return result;
}

void Search::prepare(const chess::GameRecord& game, const SearchLimits& limits, const std::atomic<bool>& stopRequested) {
    ordering_.clear();
    line_ = game.keys();
    deadline_ = std::chrono::steady_clock::now() + limits.time;
    stopRequested_ = &stopRequested;
    nodes_ = 0;
    stopped_ = false;
}

bool Search::searchRoot(const Position& position, int depth, bool scoresEveryMove, std::vector<ScoredMove>& moves) {
    constexpr int kChildPly = 1;
    Score best = -kInfinity;
    for (std::size_t index = 0; index < moves.size(); ++index) {
        ScoredMove& candidate = moves[index];
        const Window window{scoresEveryMove ? -kInfinity : best, kInfinity};
        const bool isFirst = index == 0 || scoresEveryMove;
        candidate.score = searchMove(position.after(candidate.move), depth - 1, kChildPly, window, 0, isFirst);
        if (stopped_) return false;
        // Without exact scores, a move that is not better only shows a bound: it must not tie with the best.
        if (!scoresEveryMove && index > 0 && candidate.score <= best) candidate.score = -kInfinity;
        best = std::max(best, candidate.score);
    }
    sortByScore(moves);
    return true;
}

Score Search::searchPosition(const Position& position, int depth, int ply, Window window, bool mayPass) {
    if (shouldStop()) return kDraw;
    if (isRepetition(position) || position.state().halfmoveClock >= kFiftyMovesInPlies) return kDraw;

    const bool inCheck = position.isInCheck();
    if (inCheck) ++depth;
    if (depth <= 0 || ply >= kMaxPly - 1) return searchCaptures(position, ply, window);

    if (const SearchedPosition* known = table_.find(position.key()); known != nullptr && known->depth >= depth) {
        const Score score = fromStored(known->score, ply);
        if (known->bound == Bound::Exact) return score;
        if (known->bound == Bound::AtLeast && score >= window.beta) return score;
        if (known->bound == Bound::AtMost && score <= window.alpha) return score;
    }

    if (mayPass && !inCheck && passingIsEnough(position, depth, ply, window.beta)) return window.beta;
    return searchMoves(position, depth, ply, window, inCheck);
}

bool Search::passingIsEnough(const Position& position, int depth, int ply, Score beta) {
    if (depth < kMinDepthToPass || isMateScore(beta) || !hasPiecesBesidesPawns(position)) return false;
    const Window justBelowBeta{beta - 1, beta};
    line_.push_back(position.key());
    const Score score = -searchPosition(position.afterPass(), depth - kPassReduction, ply + 1, justBelowBeta.forOpponent(), false);
    line_.pop_back();
    return !stopped_ && score >= beta;
}

Score Search::searchMoves(const Position& position, int depth, int ply, Window window, bool inCheck) {
    const SearchedPosition* known = table_.find(position.key());
    MoveList moves = chess::pseudoLegalMoves(position);
    ordering_.sort(moves, position, known != nullptr ? std::optional(known->bestMove) : std::nullopt, ply);

    const Score alphaBefore = window.alpha;
    Score best = -kInfinity;
    Move bestMove;
    int tried = 0;
    line_.push_back(position.key());
    for (const Move move : moves) {
        const Position next = position.after(move);
        if (!chess::isLegalAfterMove(next)) continue;
        const bool isLateQuietMove = tried >= kMovesBeforeReducing && depth >= kMinDepthToReduce && !inCheck && isQuiet(position, move);
        const Score score = searchMove(next, depth - 1, ply + 1, window, isLateQuietMove ? 1 : 0, tried == 0);
        ++tried;
        if (stopped_) break;
        if (score <= best) continue;
        best = score;
        bestMove = move;
        window.alpha = std::max(window.alpha, score);
        if (window.alpha >= window.beta) {
            ordering_.rememberRefutation(position, move, depth, ply);
            break;
        }
    }
    line_.pop_back();

    if (stopped_) return kDraw;
    if (tried == 0) return inCheck ? matedIn(ply) : kDraw;
    const Bound bound = best >= window.beta ? Bound::AtLeast : best > alphaBefore ? Bound::Exact : Bound::AtMost;
    table_.store({position.key(), toStored(best, ply), bestMove, static_cast<std::int8_t>(depth), bound});
    return best;
}

/// The first move gets the full window. The others only have to prove that they are not better, which is much
/// cheaper, and are searched again when they fail to.
Score Search::searchMove(const Position& next, int depth, int ply, Window window, int reduction, bool isFirst) {
    if (isFirst) return -searchPosition(next, depth, ply, window.forOpponent());
    const Window justAboveAlpha{window.alpha, window.alpha + 1};
    Score score = -searchPosition(next, depth - reduction, ply, justAboveAlpha.forOpponent());
    if (reduction > 0 && score > window.alpha) score = -searchPosition(next, depth, ply, justAboveAlpha.forOpponent());
    if (score > window.alpha && score < window.beta) score = -searchPosition(next, depth, ply, window.forOpponent());
    return score;
}

Score Search::searchCaptures(const Position& position, int ply, Window window) {
    if (shouldStop()) return kDraw;
    const Score standing = evaluator_.evaluate(position);
    if (standing >= window.beta || ply >= kMaxPly - 1) return standing;

    Score best = standing;
    window.alpha = std::max(window.alpha, standing);
    MoveList captures = chess::pseudoLegalCaptures(position);
    ordering_.sort(captures, position, std::nullopt, ply);
    for (const Move move : captures) {
        const Score mostGain = pieceValue(position.capturedBy(move).kind) + pieceValue(move.promotion) + kCaptureMargin;
        if (standing + mostGain <= window.alpha) continue;
        const Position next = position.after(move);
        if (!chess::isLegalAfterMove(next)) continue;
        const Score score = -searchCaptures(next, ply + 1, window.forOpponent());
        if (stopped_) return kDraw;
        best = std::max(best, score);
        window.alpha = std::max(window.alpha, score);
        if (window.alpha >= window.beta) break;
    }
    return best;
}

/// One earlier occurrence is enough: a side that can repeat once can repeat again.
bool Search::isRepetition(const Position& position) const {
    const auto reversible = std::min<std::size_t>(line_.size(), static_cast<std::size_t>(position.state().halfmoveClock));
    return std::find(line_.end() - static_cast<std::ptrdiff_t>(reversible), line_.end(), position.key()) != line_.end();
}

bool Search::shouldStop() {
    if (++nodes_ % kNodesBetweenTimeChecks == 0) {
        stopped_ = stopped_ || stopRequested_->load(std::memory_order_relaxed) || std::chrono::steady_clock::now() >= deadline_;
    }
    return stopped_;
}

}  // namespace nightfile::engine
