#pragma once

#include "game/game_observer.h"
#include "game/game_session.h"
#include "game/saved_game.h"

namespace nightfile::game {

/// Saves the game after every move, since Android may end the program at any time, and forgets it at the end.
class AutoSave final : public GameObserver {
public:
    AutoSave(const GameSession& session, GameStore& store) : session_(session), store_(store) {}

    void onMovePlayed(const MovePlayed&) override { store_.save(session_.snapshot()); }
    void onMovesTakenBack() override { store_.save(session_.snapshot()); }
    void onGameEnded(const chess::Outcome&) override { store_.clear(); }

private:
    const GameSession& session_;
    GameStore& store_;
};

}  // namespace nightfile::game
