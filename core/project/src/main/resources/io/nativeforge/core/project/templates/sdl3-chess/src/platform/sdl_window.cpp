#include "platform/sdl_window.h"

#include <algorithm>
#include <chrono>
#include <optional>
#include <stdexcept>

namespace nightfile::platform {
namespace {

using ui::PointerEvent;

/// Time in the background or in a slow frame does not count against the player's clock.
constexpr std::chrono::milliseconds kLongestFrame{250};

/// On a computer the program is a window shaped like a phone; Android always gives it the whole screen.
constexpr int kWindowWidth = 440;
constexpr int kWindowHeight = 880;
#ifdef SDL_PLATFORM_ANDROID
constexpr SDL_WindowFlags kWindowFlags = SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_RESIZABLE;
#else
constexpr SDL_WindowFlags kWindowFlags = SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_RESIZABLE;
#endif

/// Measures the time between frames.
class FrameTimer {
public:
    std::chrono::milliseconds next() {
        const auto now = Clock::now();
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_);
        last_ += elapsed;  // not now: what rounding leaves over goes to the next frame
        return std::min(elapsed, kLongestFrame);
    }

private:
    using Clock = std::chrono::steady_clock;
    Clock::time_point last_ = Clock::now();
};

std::optional<PointerEvent::Kind> pointerKindOf(Uint32 type) {
    switch (type) {
        case SDL_EVENT_MOUSE_BUTTON_DOWN: return PointerEvent::Kind::Down;
        case SDL_EVENT_MOUSE_BUTTON_UP: return PointerEvent::Kind::Up;
        case SDL_EVENT_MOUSE_MOTION: return PointerEvent::Kind::Move;
        case SDL_EVENT_FINGER_CANCELED: return PointerEvent::Kind::Cancel;
        default: return std::nullopt;
    }
}

bool isBackKey(const SDL_Event& event) {
    return event.type == SDL_EVENT_KEY_DOWN && (event.key.key == SDLK_AC_BACK || event.key.key == SDLK_ESCAPE);
}

ui::Point positionOf(const SDL_Event& event) {
    if (event.type == SDL_EVENT_MOUSE_MOTION) return {event.motion.x, event.motion.y};
    return {event.button.x, event.button.y};
}

}  // namespace

SdlLibrary::SdlLibrary() {
    // Back arrives as a key instead of closing the program: screens decide what it does.
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    if (!SDL_Init(SDL_INIT_VIDEO) || !TTF_Init()) throw std::runtime_error(SDL_GetError());
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) SDL_Log("No sound: %s", SDL_GetError());
}

SdlLibrary::~SdlLibrary() {
    TTF_Quit();
    SDL_Quit();
}

SdlWindow::SdlWindow(const std::string& title) {
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    if (!SDL_CreateWindowAndRenderer(title.c_str(), kWindowWidth, kWindowHeight, kWindowFlags, &window, &renderer)) {
        throw std::runtime_error(SDL_GetError());
    }
    window_.reset(window);
    renderer_.reset(renderer);
    SDL_SetRenderVSync(renderer, 1);
}

void SdlWindow::run(ui::App& app) {
    fitToWindow(app);
    FrameTimer timer;
    while (isOpen_ && app.isRunning()) {
        waitForEvents(app);
        app.update(timer.next());
        draw(app);
    }
}

void SdlWindow::waitForEvents(ui::App& app) {
    SDL_Event event;
    // Even without waiting, drawing takes until the next refresh of the screen.
    if (!SDL_WaitEventTimeout(&event, static_cast<Sint32>(app.untilNextFrame().count()))) return;
    do {
        handle(event, app);
    } while (isOpen_ && app.isRunning() && SDL_PollEvent(&event));
}

void SdlWindow::handle(const SDL_Event& event, ui::App& app) {
    if (event.type == SDL_EVENT_QUIT) {
        isOpen_ = false;
    } else if (event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || event.type == SDL_EVENT_WINDOW_SAFE_AREA_CHANGED ||
               event.type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED || event.type == SDL_EVENT_RENDER_DEVICE_RESET) {
        fitToWindow(app);
    } else if (isBackKey(event)) {
        app.onBack();
    } else {
        handlePointer(event, app);
    }
}

void SdlWindow::handlePointer(SDL_Event event, ui::App& app) const {
    // SDL also reports the first finger as a mouse, so one kind of event covers both.
    const auto kind = pointerKindOf(event.type);
    if (!kind) return;
    SDL_ConvertEventToRenderCoordinates(renderer_.get(), &event);
    app.onPointer({*kind, *kind == PointerEvent::Kind::Cancel ? ui::Point{} : positionOf(event)});
}

void SdlWindow::fitToWindow(ui::App& app) {
    int windowWidth = 0, windowHeight = 0, pixelWidth = 0, pixelHeight = 0;
    SDL_GetWindowSize(window_.get(), &windowWidth, &windowHeight);
    SDL_GetRenderOutputSize(renderer_.get(), &pixelWidth, &pixelHeight);
    SDL_Rect safe{0, 0, windowWidth, windowHeight};
    SDL_GetWindowSafeArea(window_.get(), &safe);
    const float density = windowWidth > 0 ? static_cast<float>(pixelWidth) / static_cast<float>(windowWidth) : 1;
    const float unit = std::max(SDL_GetWindowDisplayScale(window_.get()), 1.0F);

    canvas_ = std::make_unique<SdlCanvas>(renderer_.get(), unit);
    app.resize({{static_cast<float>(safe.x) * density, static_cast<float>(safe.y) * density,
                 static_cast<float>(safe.w) * density, static_cast<float>(safe.h) * density},
                unit});
}

void SdlWindow::draw(ui::App& app) {
    canvas_->beginFrame(ui::theme::kBackground);
    app.draw(*canvas_);
    canvas_->endFrame();
}

}  // namespace nightfile::platform
