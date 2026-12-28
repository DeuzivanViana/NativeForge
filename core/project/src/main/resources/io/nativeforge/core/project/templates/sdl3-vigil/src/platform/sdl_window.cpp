#include "platform/sdl_window.h"

#include <algorithm>
#include <stdexcept>

namespace vigil::platform {
namespace {

using ui::PointerAction;

constexpr Sint32 kFrameMs = 33, kDarkFrameMs = 1000, kHiddenMs = 1000;
constexpr float kUnitsAcross = 360, kWidestInDp = 480;

// On a computer the program is a window shaped like a phone; Android always gives it the whole screen.
constexpr int kWindowWidth = 440, kWindowHeight = 900;
#ifdef SDL_PLATFORM_ANDROID
constexpr SDL_WindowFlags kWindowFlags = SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_RESIZABLE;
#else
constexpr SDL_WindowFlags kWindowFlags = SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_RESIZABLE;
#endif

int64_t now() { return static_cast<int64_t>(SDL_GetTicks()); }

}  // namespace

SdlLibrary::SdlLibrary() {
    // Back arrives as a key instead of closing the program.
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    // The mini server goes on while another app is in front, for as long as Android allows it.
    SDL_SetHint(SDL_HINT_ANDROID_BLOCK_ON_PAUSE, "0");
    if (!SDL_Init(SDL_INIT_VIDEO) || !TTF_Init()) throw std::runtime_error(SDL_GetError());
    SDL_DisableScreenSaver();  // a camera must not fall asleep
}

SdlLibrary::~SdlLibrary() {
    TTF_Quit();
    SDL_Quit();
}

SdlWindow::SdlWindow(const std::string& title, WindowListener listener) : listener_(std::move(listener)) {
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    if (!SDL_CreateWindowAndRenderer(title.c_str(), kWindowWidth, kWindowHeight, kWindowFlags, &window, &renderer)) {
        throw std::runtime_error(SDL_GetError());
    }
    window_.reset(window);
    renderer_.reset(renderer);
    SDL_SetRenderVSync(renderer, 1);
}

void SdlWindow::run(ui::App& app, Device& device) {
    fitToWindow(app);
    while (open_) {
        SDL_Event event;
        const Uint64 frame = SDL_GetTicks() + static_cast<Uint64>(!visible_ ? kHiddenMs : app.isDark() ? kDarkFrameMs : kFrameMs);
        if (SDL_WaitEventTimeout(&event, static_cast<Sint32>(frame - SDL_GetTicks()))) {
            do handle(event, app);
            while (open_ && SDL_PollEvent(&event));
        }
        device.update();
        if (!visible_ || !open_) continue;
        canvas_->beginFrame({0, 0, 0});
        app.draw(*canvas_, now());
        canvas_->endFrame();
        // A dragged finger sends events faster than the picture has to change.
        if (const Uint64 done = SDL_GetTicks(); !app.isDark() && done + 8 < frame) SDL_Delay(8);
    }
}

void SdlWindow::handle(SDL_Event event, ui::App& app) {
    SDL_ConvertEventToRenderCoordinates(renderer_.get(), &event);
    // SDL reports the first finger as a mouse too, so one kind of event covers both.
    switch (event.type) {
        case SDL_EVENT_QUIT: open_ = false; break;
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_SAFE_AREA_CHANGED:
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
        case SDL_EVENT_DISPLAY_ORIENTATION: fitToWindow(app); break;
        case SDL_EVENT_RENDER_DEVICE_RESET:
            canvas_.reset();  // its textures are gone
            fitToWindow(app);
            break;
        case SDL_EVENT_WILL_ENTER_BACKGROUND:
            visible_ = false;
            app.onHidden();
            listener_.onVisible(false);
            break;
        case SDL_EVENT_DID_ENTER_FOREGROUND:
            visible_ = true;
            listener_.onVisible(true);
            break;
        case SDL_EVENT_KEY_DOWN:
            if ((event.key.key == SDLK_AC_BACK || event.key.key == SDLK_ESCAPE) && !app.onBack()) open_ = false;
            break;
        case SDL_EVENT_MOUSE_WHEEL: app.onWheel({event.wheel.mouse_x, event.wheel.mouse_y}, event.wheel.y); break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN: app.onPointer(PointerAction::Down, {event.button.x, event.button.y}, now()); break;
        case SDL_EVENT_MOUSE_BUTTON_UP: app.onPointer(PointerAction::Up, {event.button.x, event.button.y}, now()); break;
        case SDL_EVENT_MOUSE_MOTION: app.onPointer(PointerAction::Move, {event.motion.x, event.motion.y}, now()); break;
        case SDL_EVENT_FINGER_CANCELED: app.onPointer(PointerAction::Cancel, {}, now()); break;
        default: break;
    }
}

void SdlWindow::fitToWindow(ui::App& app) {
    int pixelWidth = 0, pixelHeight = 0, windowWidth = 0, windowHeight = 0;
    SDL_GetRenderOutputSize(renderer_.get(), &pixelWidth, &pixelHeight);
    SDL_GetWindowSize(window_.get(), &windowWidth, &windowHeight);
    const auto width = static_cast<float>(pixelWidth), height = static_cast<float>(pixelHeight);
    // A unit is 1/360 of the short side. A tablet counts as at most 480 dp wide, so text keeps the size it has on a phone.
    const float dp = std::max(1.0f, SDL_GetWindowDisplayScale(window_.get()));
    const float unit = std::min(std::min(width, height), kWidestInDp * dp) / kUnitsAcross;
    ui::Rect safe{0, 0, width, height};
    if (SDL_Rect area; SDL_GetWindowSafeArea(window_.get(), &area) && windowWidth > 0) {
        const float density = width / static_cast<float>(windowWidth);
        safe = {static_cast<float>(area.x) * density, static_cast<float>(area.y) * density, static_cast<float>(area.w) * density,
                static_cast<float>(area.h) * density};
    }
    if (canvas_ == nullptr || unit != unit_) {
        canvas_.reset();  // first, so there are never two sets of fonts in memory
        canvas_ = std::make_unique<SdlCanvas>(renderer_.get(), unit);
        unit_ = unit;
    }
    app.resize({{0, 0, width, height}, safe, unit});
    tellTurn();
}

void SdlWindow::tellTurn() {
    int turn = 0;
    switch (SDL_GetCurrentDisplayOrientation(SDL_GetDisplayForWindow(window_.get()))) {
        case SDL_ORIENTATION_LANDSCAPE: turn = 90; break;
        case SDL_ORIENTATION_PORTRAIT_FLIPPED: turn = 180; break;
        case SDL_ORIENTATION_LANDSCAPE_FLIPPED: turn = 270; break;
        default: break;
    }
    if (turn == turn_) return;
    turn_ = turn;
    listener_.onTurned(turn);
}

}  // namespace vigil::platform
