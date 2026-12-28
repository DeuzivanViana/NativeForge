#pragma once

#include <memory>
#include <string>

#include "platform/phone.h"
#include "platform/pinch.h"
#include "platform/sdl_canvas.h"
#include "platform/sdl_handles.h"
#include "ui/app.h"

namespace inode::platform {

// SDL itself: started before anything that uses it and stopped after.
class SdlLibrary {
public:
    SdlLibrary();
    ~SdlLibrary();
    SdlLibrary(const SdlLibrary&) = delete;
    SdlLibrary& operator=(const SdlLibrary&) = delete;
};

// The window: passes its events on to the App and draws it, sleeping while nothing changes.
class SdlWindow {
public:
    // Throws std::runtime_error when there is no screen to draw on.
    explicit SdlWindow(const std::string& title);

    SDL_Renderer* renderer() const { return renderer_.get(); }
    // Returns when the App ends or the system closes the window.
    void run(ui::App& app, Phone& phone);
    // From any thread: ends the sleep.
    static void wake();

private:
    void waitForEvents(ui::App& app, Phone& phone);
    void handle(SDL_Event event, ui::App& app, Phone& phone);
    void handleKey(const SDL_KeyboardEvent& event, ui::App& app) const;
    void handlePointer(const SDL_Event& event, ui::App& app);
    void fitToWindow(ui::App& app);
    // What is on the screen moves above the keyboard as it comes and goes.
    void followKeyboard(ui::App& app, const Phone& phone);
    void updateKeyboard(const ui::App& app);
    void draw(ui::App& app);

    WindowHandle window_;
    RendererHandle renderer_;
    std::unique_ptr<SdlCanvas> canvas_;
    float unit_ = 0;
    int keyboardHeight_ = 0;
    uint64_t keyboardLookedAt_ = 0;
    Pinch pinch_;
    bool open_ = true;
};

}  // namespace inode::platform
