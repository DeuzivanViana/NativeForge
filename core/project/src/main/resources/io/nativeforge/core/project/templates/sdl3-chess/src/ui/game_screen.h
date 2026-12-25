#pragma once

#include <optional>

#include "game/auto_save.h"
#include "game/game_session.h"
#include "game/hint_finder.h"
#include "ui/board_panel.h"
#include "ui/button.h"
#include "ui/dialog.h"
#include "ui/game_layout.h"
#include "ui/move_strip.h"
#include "ui/navigator.h"
#include "ui/player_panel.h"
#include "ui/screen.h"
#include "ui/services.h"
#include "ui/sound_effects.h"

namespace nightfile::ui {

/// A game being played: the board, both players, the moves and the buttons.
class GameScreen final : public Screen, private game::GameObserver {
public:
    /// [start] is a GameSettings for a new game or a SavedGame to go on with.
    template <typename Start>
    GameScreen(const Start& start, Services& services, Navigator& navigator)
        : services_(services),
          navigator_(navigator),
          session_(start, services.opponent),
          hints_(services.hintAdvisor, static_cast<int>(services.levels.size()) - 1),
          autoSave_(session_, services.store),
          soundEffects_(services.sound),
          board_(session_) {
        observeSession();
    }

    void resize(const Viewport& viewport) override;
    void update(std::chrono::milliseconds elapsed) override;
    void draw(Canvas& canvas) override;
    void onPointer(const PointerEvent& event) override;
    void onBack() override;
    std::chrono::milliseconds untilNextFrame() const override;

private:
    void observeSession();
    void onGameEnded(const chess::Outcome& outcome) override;

    void refreshControls();
    void drawHeader(Canvas& canvas) const;
    PlayerPanel panelOf(chess::Color color) const;
    void onToolbar(const PointerEvent& event);
    void onHeader(const PointerEvent& event);
    void askToResign();
    void showResult();
    void open(Dialog dialog);

    Services& services_;
    Navigator& navigator_;

    game::GameSession session_;
    game::HintFinder hints_;
    game::AutoSave autoSave_;
    SoundEffects soundEffects_;

    Viewport viewport_;
    GameLayout layout_;
    BoardPanel board_;
    MoveStrip moves_;
    std::optional<Dialog> dialog_;

    Button back_{Icon::Back};
    Button end_{Icon::Flag};  ///< Resigns; once the game is over, shows the result again.
    Button flip_{Icon::Flip, "Flip"};
    Button takeBack_{Icon::TakeBack, "Take back"};
    Button hint_{Icon::Hint, "Hint"};
    Button previous_{Icon::Previous, "Previous"};
    Button next_{Icon::Next, "Next"};
};

}  // namespace nightfile::ui
