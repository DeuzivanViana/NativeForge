#pragma once

#include <chrono>
#include <functional>
#include <memory>

#include "ui/menu_choices.h"
#include "ui/navigator.h"
#include "ui/screen.h"
#include "ui/services.h"

namespace nightfile::ui {

/// Shows one screen at a time and passes on what happens to it.
class App final : public Navigator {
public:
    /// Opens on the menu.
    explicit App(Services services);

    void resize(const Viewport& viewport);
    void update(std::chrono::milliseconds elapsed);
    void draw(Canvas& canvas);
    void onPointer(const PointerEvent& event);
    void onBack();
    std::chrono::milliseconds untilNextFrame() const;
    bool isRunning() const { return isRunning_; }

    void showMenu() override;
    void startGame(const game::GameSettings& settings) override;
    void resumeSavedGame() override;
    void quit() override { isRunning_ = false; }

private:
    using ScreenFactory = std::function<std::unique_ptr<Screen>()>;

    /// A screen asks for the next one from inside its own code, so the change waits until it has returned.
    void changeScreen(ScreenFactory factory) { nextScreen_ = std::move(factory); }
    void applyScreenChange();

    Services services_;
    MenuChoices choices_;
    Viewport viewport_;
    std::unique_ptr<Screen> screen_;
    ScreenFactory nextScreen_;
    bool isRunning_ = true;
};

}  // namespace nightfile::ui
