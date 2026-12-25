#pragma once

#include <optional>

#include "game/game_observer.h"
#include "game/move_advisor.h"

namespace nightfile::game {

/// Asks a strong advisor for a move to show the player; the hint goes away when the position changes.
class HintFinder final : public GameObserver {
public:
    HintFinder(MoveAdvisor& advisor, int level) : advisor_(advisor), level_(level) {}
    ~HintFinder() override { advisor_.cancel(); }

    void request(const chess::GameRecord& game) {
        dismiss();
        advisor_.start(game, level_, std::nullopt);
        isSearching_ = true;
    }

    void update() {
        if (!isSearching_) return;
        hint_ = advisor_.takeMove();
        isSearching_ = !hint_.has_value();
    }

    void dismiss() {
        if (isSearching_) advisor_.cancel();
        isSearching_ = false;
        hint_.reset();
    }

    bool isSearching() const { return isSearching_; }
    const std::optional<chess::Move>& hint() const { return hint_; }

    void onMovePlayed(const MovePlayed&) override { dismiss(); }
    void onMovesTakenBack() override { dismiss(); }
    void onGameEnded(const chess::Outcome&) override { dismiss(); }

private:
    MoveAdvisor& advisor_;
    int level_;
    bool isSearching_ = false;
    std::optional<chess::Move> hint_;
};

}  // namespace nightfile::game
