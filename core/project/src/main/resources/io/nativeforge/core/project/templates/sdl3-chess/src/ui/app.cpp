#include "ui/app.h"

#include <utility>

#include "ui/game_screen.h"
#include "ui/menu_screen.h"

namespace nightfile::ui {

App::App(Services services) : services_(std::move(services)) {
    showMenu();
    applyScreenChange();
}

void App::resize(const Viewport& viewport) {
    viewport_ = viewport;
    screen_->resize(viewport);
}

void App::update(std::chrono::milliseconds elapsed) {
    screen_->update(elapsed);
    applyScreenChange();
}

void App::draw(Canvas& canvas) { screen_->draw(canvas); }

void App::onPointer(const PointerEvent& event) {
    screen_->onPointer(event);
    applyScreenChange();
}

void App::onBack() {
    screen_->onBack();
    applyScreenChange();
}

std::chrono::milliseconds App::untilNextFrame() const { return screen_->untilNextFrame(); }

void App::showMenu() {
    changeScreen([this] { return std::make_unique<MenuScreen>(choices_, services_, *this); });
}

void App::startGame(const game::GameSettings& settings) {
    services_.store.clear();
    changeScreen([this, settings] { return std::make_unique<GameScreen>(settings, services_, *this); });
}

void App::resumeSavedGame() {
    const auto saved = services_.store.load();
    if (!saved) return;
    changeScreen([this, game = *saved] { return std::make_unique<GameScreen>(game, services_, *this); });
}

void App::applyScreenChange() {
    if (!nextScreen_) return;
    const ScreenFactory create = std::exchange(nextScreen_, nullptr);
    screen_.reset();  // the old game stops using the opponent before the new one starts
    screen_ = create();
    screen_->resize(viewport_);
}

}  // namespace nightfile::ui
