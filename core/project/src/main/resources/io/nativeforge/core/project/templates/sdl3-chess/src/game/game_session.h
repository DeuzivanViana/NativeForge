#pragma once

#include <chrono>
#include <optional>
#include <vector>

#include "chess/game_record.h"
#include "chess/outcome.h"
#include "game/chess_clock.h"
#include "game/game_observer.h"
#include "game/game_settings.h"
#include "game/move_advisor.h"
#include "game/saved_game.h"

namespace nightfile::game {

/// A game between the player and an opponent: whose turn it is, the clocks, the premove and the end.
class GameSession {
public:
    GameSession(const GameSettings& settings, MoveAdvisor& opponent);
    /// Goes on with a saved game.
    GameSession(const SavedGame& saved, MoveAdvisor& opponent);
    ~GameSession();

    GameSession(const GameSession&) = delete;
    GameSession& operator=(const GameSession&) = delete;

    /// [observer] must outlive the session.
    void addObserver(GameObserver& observer) { observers_.push_back(&observer); }

    /// Lets time pass: clocks run and the opponent's move is played when it is ready.
    void update(std::chrono::milliseconds elapsed);

    /// Plays the player's move; false when it is not legal now.
    bool play(chess::Move move);
    /// Stores a move to play as soon as the opponent has moved, if it is legal then.
    void setPremove(chess::Move move);
    void cancelPremove() { premove_.reset(); }
    /// Goes back to the player's previous turn.
    void takeBack();
    bool canTakeBack() const;
    void resign();

    const GameSettings& settings() const { return settings_; }
    const chess::GameRecord& record() const { return record_; }
    const ChessClock& clock() const { return clock_; }
    const std::optional<chess::Outcome>& outcome() const { return outcome_; }
    const std::optional<chess::Move>& premove() const { return premove_; }
    bool isOver() const { return outcome_.has_value(); }
    bool isPlayersTurn() const { return !isOver() && record_.current().sideToMove() == settings_.playerColor; }
    bool isOpponentsTurn() const { return !isOver() && !isPlayersTurn(); }

    SavedGame snapshot() const;

private:
    void runClock(std::chrono::milliseconds elapsed);
    void apply(chess::Move move);
    void playPremove();
    void askOpponent();
    void finish(const chess::Outcome& outcome);
    /// Moves to undo to reach the player's previous turn.
    int pliesToTakeBack() const { return isPlayersTurn() ? 2 : 1; }
    bool isLegal(chess::Move move) const;

    GameSettings settings_;
    MoveAdvisor& opponent_;
    chess::GameRecord record_;
    ChessClock clock_;
    std::optional<chess::Move> premove_;
    std::optional<chess::Outcome> outcome_;
    std::vector<GameObserver*> observers_;
};

}  // namespace nightfile::game
