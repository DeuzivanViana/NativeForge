#pragma once

#include "ui/button.h"
#include "ui/choice_row.h"
#include "ui/level_card.h"
#include "ui/menu_choices.h"
#include "ui/navigator.h"
#include "ui/screen.h"
#include "ui/services.h"

namespace nightfile::ui {

/// Where a game is set up: level, side and clock.
class MenuScreen final : public Screen {
public:
    /// [choices] outlives the screen and keeps what the player picks.
    MenuScreen(MenuChoices& choices, Services& services, Navigator& navigator);

    void resize(const Viewport& viewport) override;
    void update(std::chrono::milliseconds) override {}
    void draw(Canvas& canvas) override;
    void onPointer(const PointerEvent& event) override;
    void onBack() override { navigator_.quit(); }
    std::chrono::milliseconds untilNextFrame() const override { return kNothingToDraw; }

private:
    game::GameSettings chosenSettings() const;
    void toggleSound();

    MenuChoices& choices_;
    Services& services_;
    Navigator& navigator_;
    bool hasSavedGame_;

    float unit_ = 1;
    Rect title_;
    Rect sideLabel_;
    Rect timeLabel_;
    LevelCard level_;
    ChoiceRow side_;
    ChoiceRow time_;
    Button sound_{Icon::SoundOn};
    Button resume_{"Continue your game", Button::Style::Raised};
    Button play_{"Play", Button::Style::Primary};
};

}  // namespace nightfile::ui
