#pragma once

#include <memory>
#include <string>

#include "platform/sdl_canvas.h"
#include "platform/sdl_handles.h"
#include "ui/app.h"

namespace nightfile::platform {

/// SDL itself: started before anything that uses it and stopped after.
class SdlLibrary {
public:
    SdlLibrary();
    ~SdlLibrary();
    SdlLibrary(const SdlLibrary&) = delete;
    SdlLibrary& operator=(const SdlLibrary&) = delete;
};

/// The window: passes on its events to the App and draws it, sleeping while nothing changes.
class SdlWindow {
public:
    /// Throws std::runtime_error when there is no screen to draw on.
    explicit SdlWindow(const std::string& title);

    /// Returns when the App ends or the system closes the window.
    void run(ui::App& app);

private:
    void waitForEvents(ui::App& app);
    void handle(const SDL_Event& event, ui::App& app);
    void handlePointer(SDL_Event event, ui::App& app) const;
    void fitToWindow(ui::App& app);
    void draw(ui::App& app);

    WindowHandle window_;
    RendererHandle renderer_;
    std::unique_ptr<SdlCanvas> canvas_;
    bool isOpen_ = true;
};

}  // namespace nightfile::platform
