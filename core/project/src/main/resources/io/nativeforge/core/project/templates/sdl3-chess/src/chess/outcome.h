#pragma once

#include <optional>

#include "chess/game_record.h"

namespace nightfile::chess {

enum class EndReason {
    Checkmate,
    Resignation,
    Timeout,
    Stalemate,
    InsufficientMaterial,
    ThreefoldRepetition,
    FiftyMoveRule,
    TimeoutWithoutMaterial,
};

/// How a game ended; no winner means a draw.
struct Outcome {
    EndReason reason;
    std::optional<Color> winner;

    bool isDraw() const { return !winner.has_value(); }
    bool operator==(const Outcome&) const = default;
};

/// The end the rules give the current position, or nothing while the game goes on. Threefold repetition and
/// the fifty-move rule end the game by themselves, as in online play.
std::optional<Outcome> outcomeOnBoard(const GameRecord& game);

/// The end when [loser] runs out of time: a draw if the other side could never give mate.
Outcome outcomeOnTimeout(const Board& board, Color loser);

/// True when neither side can give mate with the pieces left.
bool isMaterialInsufficient(const Board& board);

}  // namespace nightfile::chess
