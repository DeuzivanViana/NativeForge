#pragma once

#include <memory>
#include <string>

#include "platform/gl_canvas.h"
#include "platform/pinch.h"
#include "platform/sdl_handles.h"
#include "platform/sdl_phone.h"
#include "ui/app.h"

namespace claquete::platform {

// SDL itself: started before anything that uses it and stopped after.
class SdlLibrary {
public:
    SdlLibrary();
    ~SdlLibrary();
    SdlLibrary(const SdlLibrary&) = delete;
    SdlLibrary& operator=(const SdlLibrary&) = delete;
};

// The window with its OpenGL context: passes its events on to the App and draws it, sleeping while nothing changes.
class SdlWindow {
public:
    // Throws std::runtime_error when there is no screen or no OpenGL ES 3.
    explicit SdlWindow(const std::string& title);
    ~SdlWindow();
    SdlWindow(const SdlWindow&) = delete;
    SdlWindow& operator=(const SdlWindow&) = delete;

    SDL_Window* handle() const { return window_.get(); }
    // Returns when the App ends or the system closes the window.
    void run(ui::App& app, SdlPhone& phone, Mailbox& mailbox);
    // One turn of run(), without waiting.
    void step(ui::App& app, SdlPhone& phone, Mailbox& mailbox);
    // From any thread: ends the sleep.
    static void wake();

private:
    void waitForEvents(const ui::App& app);
    void handle(const SDL_Event& event, ui::App& app);
    void handlePointer(const SDL_Event& event, ui::App& app);
    void fitToWindow(ui::App& app);
    // What is on the screen moves above the keyboard as it comes and goes.
    void followKeyboard(ui::App& app, const SdlPhone& phone);
    void updateKeyboard(const ui::App& app);

    WindowHandle window_;
    SDL_GLContext context_ = nullptr;
    std::unique_ptr<GlCanvas> canvas_;
    float unit_ = 0;
    ui::Point density_{1, 1}, size_;  // pixels in a window coordinate, and all of them
    int keyboardHeight_ = 0;
    uint64_t keyboardLookedAt_ = 0;
    PinchTracker pinch_;
    bool open_ = true, fitted_ = false;
};

}  // namespace claquete::platform
