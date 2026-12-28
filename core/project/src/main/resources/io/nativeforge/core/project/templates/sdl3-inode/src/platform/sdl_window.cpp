#include "platform/sdl_window.h"

#include <algorithm>
#include <optional>
#include <stdexcept>

namespace inode::platform {
namespace {

using ui::Key;
using ui::PointerAction;

constexpr Sint32 kFrameMs = 8, kIdleMs = 1000;
constexpr Sint32 kKeyboardMs = 80;  // how often to look at the keyboard while text can be typed
constexpr float kUnitsAcross = 360, kWidestInDp = 480;

// On a computer the program is a window shaped like a phone; Android always gives it the whole screen.
constexpr int kWindowWidth = 440, kWindowHeight = 880;
#ifdef SDL_PLATFORM_ANDROID
constexpr SDL_WindowFlags kWindowFlags = SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_RESIZABLE;
#else
constexpr SDL_WindowFlags kWindowFlags = SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_RESIZABLE;
#endif

std::optional<Key> keyOf(const SDL_KeyboardEvent& event) {
    switch (event.key) {
        case SDLK_AC_BACK:
        case SDLK_ESCAPE: return Key::Back;
        case SDLK_RETURN:
        case SDLK_KP_ENTER: return Key::Enter;
        case SDLK_BACKSPACE: return Key::Backspace;
        case SDLK_UP: return Key::Up;
        case SDLK_DOWN: return Key::Down;
        case SDLK_LEFT: return Key::Left;
        case SDLK_RIGHT: return Key::Right;
        case SDLK_PAGEUP: return Key::PageUp;
        case SDLK_PAGEDOWN: return Key::PageDown;
        case SDLK_HOME: return Key::Home;
        case SDLK_END: return Key::End;
        case SDLK_TAB: return Key::Tab;
        case SDLK_F5: return Key::Refresh;
        case SDLK_DELETE: return Key::Delete;
        case SDLK_A: return (event.mod & SDL_KMOD_CTRL) != 0 ? std::optional(Key::SelectAll) : std::nullopt;
        default: return std::nullopt;
    }
}

}  // namespace

SdlLibrary::SdlLibrary() {
    // Back arrives as a key instead of closing the program: it leaves dialogs, viewers and folders first.
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    if (!SDL_Init(SDL_INIT_VIDEO) || !TTF_Init()) throw std::runtime_error(SDL_GetError());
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

void SdlWindow::wake() {
    SDL_Event event{};
    event.type = SDL_EVENT_USER;
    SDL_PushEvent(&event);
}

void SdlWindow::run(ui::App& app, Phone& phone) {
    fitToWindow(app);
    while (open_ && app.isRunning()) {
        waitForEvents(app, phone);
        phone.update();
        followKeyboard(app, phone);
        app.update(SDL_GetTicks());
        updateKeyboard(app);
        draw(app);
    }
}

void SdlWindow::waitForEvents(ui::App& app, Phone& phone) {
    SDL_Event event;
    // The keyboard slides in and out without telling.
    const bool followsKeyboard = keyboardHeight_ > 0 || SDL_TextInputActive(window_.get());
    if (!SDL_WaitEventTimeout(&event, app.isAnimating() ? kFrameMs : followsKeyboard ? kKeyboardMs : kIdleMs)) return;
    do {
        handle(event, app, phone);
    } while (open_ && app.isRunning() && SDL_PollEvent(&event));
}

void SdlWindow::handle(SDL_Event event, ui::App& app, Phone& phone) {
    SDL_ConvertEventToRenderCoordinates(renderer_.get(), &event);
    switch (event.type) {
        case SDL_EVENT_QUIT: open_ = false; break;
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_SAFE_AREA_CHANGED:
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED: fitToWindow(app); break;
        case SDL_EVENT_RENDER_DEVICE_RESET:
            canvas_.reset();  // its textures are gone
            app.onTexturesLost();
            fitToWindow(app);
            break;
        case SDL_EVENT_DID_ENTER_FOREGROUND:
            phone.onReturn();
            app.onReturn();
            break;
        case SDL_EVENT_WINDOW_FOCUS_GAINED: app.onReturn(); break;  // a question of the system was over the program
        case SDL_EVENT_KEY_DOWN: handleKey(event.key, app); break;
        case SDL_EVENT_TEXT_INPUT: app.onText(event.text.text); break;
        case SDL_EVENT_MOUSE_WHEEL: app.onWheel({event.wheel.mouse_x, event.wheel.mouse_y}, event.wheel.y); break;
        default: handlePointer(event, app); break;
    }
}

void SdlWindow::handleKey(const SDL_KeyboardEvent& event, ui::App& app) const {
    if (const auto key = keyOf(event)) app.onKey(*key, SDL_GetTicks());
}

void SdlWindow::handlePointer(const SDL_Event& event, ui::App& app) {
    const bool wasPinching = pinch_.isActive();
    if (const auto zoom = pinch_.handle(event)) app.onZoom(*zoom);
    const uint64_t now = SDL_GetTicks();
    if (pinch_.isActive()) {
        if (!wasPinching) app.onPointer(PointerAction::Cancel, {}, now);
        return;
    }
    // SDL reports the first finger as a mouse too, so one kind of event covers both.
    switch (event.type) {
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            if (event.button.button == SDL_BUTTON_LEFT) app.onPointer(PointerAction::Down, {event.button.x, event.button.y}, now);
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (event.button.button == SDL_BUTTON_LEFT) app.onPointer(PointerAction::Up, {event.button.x, event.button.y}, now);
            break;
        case SDL_EVENT_MOUSE_MOTION: app.onPointer(PointerAction::Move, {event.motion.x, event.motion.y}, now); break;
        case SDL_EVENT_FINGER_CANCELED: app.onPointer(PointerAction::Cancel, {}, now); break;
        default: break;
    }
}

void SdlWindow::fitToWindow(ui::App& app) {
    int pixelWidth = 0, pixelHeight = 0, windowWidth = 0, windowHeight = 0;
    SDL_GetRenderOutputSize(renderer_.get(), &pixelWidth, &pixelHeight);
    SDL_GetWindowSize(window_.get(), &windowWidth, &windowHeight);
    const auto width = static_cast<float>(pixelWidth), height = static_cast<float>(pixelHeight);

    // A unit is 1/360 of the short side. A tablet counts as at most 480 dp wide, so text keeps the size it has on a
    // phone and the extra room shows more rows.
    const float dp = std::max(1.0f, SDL_GetWindowDisplayScale(window_.get()));
    const float unit = std::min(std::min(width, height), kWidestInDp * dp) / kUnitsAcross;

    // The safe area leaves out the status bar, rounded corners and camera cutouts.
    ui::Rect safe{0, 0, width, height};
    if (SDL_Rect area; SDL_GetWindowSafeArea(window_.get(), &area) && windowWidth > 0) {
        const float density = width / static_cast<float>(windowWidth);
        safe = {static_cast<float>(area.x) * density, static_cast<float>(area.y) * density, static_cast<float>(area.w) * density,
                static_cast<float>(area.h) * density};
    }
    safe.h = std::max(height / 4, std::min(safe.h, height - static_cast<float>(keyboardHeight_) - safe.y));
    if (canvas_ == nullptr || unit != unit_) {
        canvas_.reset();  // first, so there are never two sets of fonts in memory
        canvas_ = std::make_unique<SdlCanvas>(renderer_.get(), unit);
        unit_ = unit;
    }
    app.resize({{0, 0, width, height}, safe, unit});
}

void SdlWindow::followKeyboard(ui::App& app, const Phone& phone) {
    const bool open = SDL_TextInputActive(window_.get());
    const uint64_t now = SDL_GetTicks();
    if ((!open && keyboardHeight_ == 0) || now - keyboardLookedAt_ < kKeyboardMs) return;
    keyboardLookedAt_ = now;
    const int covered = phone.keyboardHeight();
    if (covered == keyboardHeight_) return;
    keyboardHeight_ = covered;
    fitToWindow(app);
}

void SdlWindow::updateKeyboard(const ui::App& app) {
    const bool wanted = app.wantsKeyboard();
    if (wanted == SDL_TextInputActive(window_.get())) return;
    if (wanted) SDL_StartTextInput(window_.get());
    else SDL_StopTextInput(window_.get());
}

void SdlWindow::draw(ui::App& app) {
    canvas_->beginFrame(ui::color::background);
    app.draw(*canvas_, SDL_GetTicks());
    canvas_->endFrame();
}

}  // namespace inode::platform
