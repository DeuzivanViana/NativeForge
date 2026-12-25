#pragma once

#include "game/game_observer.h"
#include "ui/sound.h"

namespace nightfile::ui {

/// Gives each event of a game its sound.
class SoundEffects final : public game::GameObserver {
public:
    explicit SoundEffects(SoundPlayer& player) : player_(player) {}

    void onMovePlayed(const game::MovePlayed& event) override { player_.play(soundOf(event)); }
    void onGameEnded(const chess::Outcome&) override { player_.play(Sound::GameEnd); }

private:
    static Sound soundOf(const game::MovePlayed& event) {
        if (event.givesCheck) return Sound::Check;
        if (event.isCapture) return Sound::Capture;
        if (event.isCastling) return Sound::Castle;
        return Sound::Move;
    }

    SoundPlayer& player_;
};

}  // namespace nightfile::ui
