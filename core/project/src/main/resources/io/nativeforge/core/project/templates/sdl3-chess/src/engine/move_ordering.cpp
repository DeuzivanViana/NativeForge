#include "engine/move_ordering.h"

#include <algorithm>
#include <functional>
#include <utility>

#include "engine/evaluation_terms.h"

namespace nightfile::engine {
namespace {

constexpr int kBestBeforePriority = 1'000'000;
constexpr int kCapturePriority = 100'000;
constexpr int kKillerPriority = 90'000;
constexpr int kHistoryLimit = 80'000;

/// Valuable victims first and, among equal ones, cheap attackers first.
int capturePriority(chess::Piece victim, chess::Piece attacker, chess::Move move) {
    const Score gain = pieceValue(victim.kind) + pieceValue(move.promotion);
    return kCapturePriority + gain * 10 - pieceValue(attacker.kind) / 10;
}

}  // namespace

void MoveOrdering::sort(chess::MoveList& moves, const chess::Position& position, std::optional<chess::Move> bestBefore,
                        int ply) const {
    std::vector<std::pair<int, chess::Move>> ranked;
    ranked.reserve(moves.size());
    for (const chess::Move move : moves) ranked.emplace_back(priorityOf(move, position, bestBefore, ply), move);
    std::ranges::stable_sort(ranked, std::ranges::greater{}, [](const auto& entry) { return entry.first; });
    std::ranges::transform(ranked, moves.begin(), [](const auto& entry) { return entry.second; });
}

int MoveOrdering::priorityOf(chess::Move move, const chess::Position& position, std::optional<chess::Move> bestBefore,
                             int ply) const {
    if (move == bestBefore) return kBestBeforePriority;
    const chess::Piece moved = position.board().at(move.from);
    if (position.isCapture(move) || move.isPromotion()) return capturePriority(position.capturedBy(move), moved, move);
    if (std::ranges::find(killers_[ply], move) != killers_[ply].end()) return kKillerPriority;
    return history_[chess::indexOf(moved.color)][chess::indexOf(moved.kind)][move.to.index()];
}

void MoveOrdering::rememberRefutation(const chess::Position& position, chess::Move move, int depth, int ply) {
    if (position.isCapture(move) || move.isPromotion()) return;
    auto& killers = killers_[ply];
    if (killers.front() != move) {
        killers.back() = killers.front();
        killers.front() = move;
    }
    const chess::Piece moved = position.board().at(move.from);
    int& success = history_[chess::indexOf(moved.color)][chess::indexOf(moved.kind)][move.to.index()];
    success = std::min(success + depth * depth, kHistoryLimit);
}

void MoveOrdering::clear() {
    killers_ = {};
    history_ = {};
}

}  // namespace nightfile::engine
