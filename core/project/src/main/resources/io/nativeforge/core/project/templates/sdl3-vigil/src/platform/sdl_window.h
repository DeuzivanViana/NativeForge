#pragma once

#include <functional>
#include <memory>
#include <string>

#include "platform/device.h"
#include "platform/sdl_canvas.h"
#include "platform/sdl_handles.h"
#include "ui/app.h"

namespace vigil::platform {

// SDL itself: started before anything that uses it and stopped after.
class SdlLibrary {
public:
    SdlLibrary();
    ~SdlLibrary();
    SdlLibrary(const SdlLibrary&) = delete;
    SdlLibrary& operator=(const SdlLibrary&) = delete;
};

// What the window tells the rest of the program.
struct WindowListener {
    std::function<void(bool visible)> onVisible;
    // Degrees that the phone is turned to its left from upright.
    std::function<void(int degrees)> onTurned;
};

// The window: passes its events on to the App and draws it.
class SdlWindow {
public:
    // Throws std::runtime_error when there is no screen to draw on.
    SdlWindow(const std::string& title, WindowListener listener);

    // Returns when the user leaves or the system closes the window.
    void run(ui::App& app, Device& device);

private:
    void handle(SDL_Event event, ui::App& app);
    void fitToWindow(ui::App& app);
    void tellTurn();

    WindowListener listener_;
    WindowHandle window_;
    RendererHandle renderer_;
    std::unique_ptr<SdlCanvas> canvas_;
    float unit_ = 0;
    int turn_ = -1;
    bool open_ = true, visible_ = true;
};

}  // namespace vigil::platform
