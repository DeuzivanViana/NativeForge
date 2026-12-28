#pragma once

#include <functional>
#include <memory>
#include <string_view>
#include <vector>

#include "ui/canvas.h"
#include "ui/features.h"
#include "ui/pointer.h"
#include "ui/thumbnails.h"
#include "ui/toast.h"
#include "ui/workbench.h"

namespace inode::ui {

// The program without a window: gets input and time, and draws on a canvas. It keeps the stack of layers, sends each
// gesture to the right one and runs the jobs.
class App final : public Workbench {
public:
    struct Parts {
        browser::Services services;
        browser::SettingsStore& settings;
        PictureLoader& pictures;
        Features features;
        std::function<void()> wake;  // from any thread: makes the event loop look at the App again
    };
    explicit App(Parts parts);
    ~App() override;

    // ---------------------------------------------------------------- from the window
    void resize(const Viewport& viewport);
    void onPointer(PointerAction action, Point at, uint64_t now);
    void onZoom(const Zoom& zoom);
    void onWheel(Point at, float steps);
    void onKey(Key key, uint64_t now);
    void onText(std::string_view text);
    void onReturn();  // the program is in front again: files and permissions may have changed
    void onTexturesLost() { thumbnails_.forgetAll(); }
    void update(uint64_t now);
    void draw(Canvas& canvas, uint64_t now);

    bool isRunning() const { return running_; }
    bool isAnimating() const;
    bool wantsKeyboard() const { return layers_.back()->wantsKeyboard(); }

    // ---------------------------------------------------------------- Workbench
    browser::Browser& browser() override { return browser_; }
    const browser::Services& services() const override { return parts_.services; }
    const Features& features() const override { return parts_.features; }
    PictureLoader& pictures() override { return parts_.pictures; }
    Thumbnails& thumbnails() override { return thumbnails_; }
    void show(std::unique_ptr<Layer> layer) override;
    void close(const Layer& layer) override;
    void notify(std::string message, Tone tone) override;
    void run(std::string title, Job::Work work, Job::Done done) override;

private:
    Layer& top() { return *layers_.back(); }
    void back(uint64_t now);
    void released(Pointer::Release release, Point at, uint64_t now);
    void tapped(Point at, uint64_t now);
    void fling(uint64_t now);
    void stopScrolling();
    void finishJob();
    void saveSettings();

    Parts parts_;
    browser::Settings saved_;
    browser::Browser browser_;
    Thumbnails thumbnails_;
    Viewport viewport_;
    TouchMap touch_;
    Pointer pointer_;
    Toast toast_;

    std::vector<std::unique_ptr<Layer>> layers_;  // the first is the browser, and never closes
    std::vector<std::unique_ptr<Layer>> closed_;  // kept until nothing of theirs can be running

    std::unique_ptr<Job> job_;
    const Layer* jobSheet_ = nullptr;

    TouchMap::Scroll scroll_;     // the area being dragged or flung
    float flingVelocity_ = 0;     // pixels per second
    uint64_t lastUpdate_ = 0, lastLook_ = 0;
    uint64_t lastTap_ = 0, lastBack_ = 0;
    browser::Storage::Access access_;
    bool running_ = true;
};

}  // namespace inode::ui
