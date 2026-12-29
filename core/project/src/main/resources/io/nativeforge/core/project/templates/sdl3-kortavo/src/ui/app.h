#pragma once

#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "ui/gestures.h"
#include "ui/screen.h"

namespace kortavo::ui {

// The program as the window sees it: events go in, pictures come out. Shows one screen, and dialogs, progress and
// messages over it.
class App final : public Host {
public:
    explicit App(studio::Tools tools);
    ~App() override;

    // ---------------------------------------------------------------- from the window
    void resize(const Viewport& view);
    void onPointer(PointerAction action, Point at, uint64_t now) { gestures_.onPointer(action, at, now); }
    void onPinch(const Pinch& pinch) { gestures_.onPinch(pinch); }
    void onPinchEnd() { gestures_.onPinchEnd(); }
    void onKey(Key key);
    void onText(std::string_view text);
    void onPause();
    void onGraphicsLost();

    void update(uint64_t now);
    void draw(Canvas& canvas, uint64_t now);
    // In how many seconds a frame is due even when no event comes.
    float nextFrame() const { return gestures_.isWaiting() ? std::min(nextFrame_, 0.03f) : nextFrame_; }
    bool isRunning() const { return running_; }
    bool wantsKeyboard() const;

    // ---------------------------------------------------------------- Host
    void openProject(const std::string& id) override;
    void goHome() override;
    void ask(Dialog dialog) override;
    void say(std::string message) override;
    studio::Tools& tools() override { return tools_; }
    studio::Worker& worker() override { return worker_; }
    studio::Worker& background() override { return background_; }
    engine::Samples& samples() override { return samples_; }
    bool isTouched() const override { return gestures_.isActive(); }

private:
    void show(std::unique_ptr<Screen> screen);
    void closeDialog();
    void updateSystemBars();
    void drawProgress(Painter& p, const Rect& safe);
    void drawMessage(Painter& p, const Rect& safe);

    studio::Tools tools_;
    engine::Samples samples_;
    TouchMap touch_;
    Gestures gestures_{touch_};
    Viewport view_;
    std::unique_ptr<Screen> screen_;
    std::unique_ptr<Dialog> dialog_;
    // Closed, but a finger that is still down may point at them.
    std::vector<std::unique_ptr<Screen>> oldScreens_;
    std::vector<std::unique_ptr<Dialog>> oldDialogs_;
    std::string message_;
    uint64_t messageUntil_ = 0, now_ = 0, lastDraw_ = 0;
    float nextFrame_ = 0;
    std::optional<std::pair<bool, Color>> bars_;  // as the phone was asked for them
    bool running_ = true;
    studio::Worker background_, worker_;  // last: their jobs end before what they use
};

}  // namespace kortavo::ui
